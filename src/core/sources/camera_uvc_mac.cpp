// USB video class controls on macOS (camera_uvc_mac.hpp). The descriptors say which unit has the exposure controls; a request is a class request
// to the video control interface on the device's own control endpoint (UVC 1.5, 4.2.2 and table A-9 to A-13).
#include "camera_uvc_mac.hpp"

#include <IOKit/IOCFPlugIn.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/usb/IOUSBLib.h>
#include <IOKit/usb/USB.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <vector>

namespace oi::standard_camera::uvc {

namespace {

constexpr std::uint8_t kSetCur = 0x01, kGetCur = 0x81, kGetMin = 0x82, kGetMax = 0x83;
constexpr std::uint8_t kCtAeModeControl = 0x02, kCtExposureTimeAbsolute = 0x04;
constexpr int kCtAeModeBit = 1, kCtExposureTimeBit = 3;  // in the camera terminal's bmControls
constexpr std::uint8_t kAeManual = 0x01;                 // bit 0 of the AE mode: manual exposure, manual iris
constexpr double kUnitMs = 0.1;                          // the exposure time is in units of 100 µs

}  // namespace

struct Controls::Impl {
  IOUSBDeviceInterface942** device = nullptr;
  bool opened = false;
  int interface_number = -1;
  int camera_unit = -1;
  bool has_exposure_time = false, has_ae_mode = false;

  ~Impl() {
    if (device) {
      if (opened) (*device)->USBDeviceClose(device);
      (*device)->Release(device);
    }
  }

  /// A class request to the video control interface, for the unit and control selector; false when the device stalled or the system refused.
  bool request(bool set, std::uint8_t what, std::uint8_t selector, void* data, std::uint16_t length, std::string& why) {
    IOUSBDevRequest r{};
    r.bmRequestType = USBmakebmRequestType(set ? kUSBOut : kUSBIn, kUSBClass, kUSBInterface);
    r.bRequest = what;
    r.wValue = static_cast<UInt16>(selector << 8);
    r.wIndex = static_cast<UInt16>((camera_unit << 8) | interface_number);
    r.wLength = length;
    r.pData = data;
    IOReturn status = (*device)->DeviceRequest(device, &r);
    if (status == kIOReturnNotOpen && !opened) {
      if ((*device)->USBDeviceOpen(device) == kIOReturnSuccess) {
        opened = true;
        status = (*device)->DeviceRequest(device, &r);
      }
    }
    if (status != kIOReturnSuccess) {
      why = "the camera's control request failed (IOKit " + std::to_string(static_cast<int>(status)) + ")";
      return false;
    }
    return true;
  }

  /// Reads the configuration descriptor for the video control interface and its camera terminal.
  void read_descriptors() {
    IOUSBConfigurationDescriptorPtr config = nullptr;
    if ((*device)->GetConfigurationDescriptorPtr(device, 0, &config) != kIOReturnSuccess || !config) return;
    const auto* p = reinterpret_cast<const std::uint8_t*>(config);
    const std::size_t total = std::min<std::size_t>(config->wTotalLength, 4096);
    bool in_video_control = false;
    for (std::size_t at = 0; at + 2 <= total && p[at] >= 2;) {
      const std::uint8_t length = p[at], type = p[at + 1];
      if (at + length > total) break;
      if (type == 4 && length >= 9) {  // interface descriptor
        in_video_control = p[at + 5] == 14 && p[at + 6] == 1;  // class video, subclass video control
        if (in_video_control && interface_number < 0) interface_number = p[at + 2];
      } else if (type == 0x24 && in_video_control && length >= 8 && p[at + 2] == 2) {  // input terminal
        const int terminal_type = p[at + 4] | (p[at + 5] << 8);
        if (terminal_type == 0x0201 && length >= 16) {  // the camera terminal
          camera_unit = p[at + 3];
          const int size = p[at + 14];
          auto bit = [&](int n) { return 15 + n / 8 < static_cast<int>(length) && n / 8 < size && (p[at + 15 + n / 8] >> (n % 8) & 1); };
          has_ae_mode = bit(kCtAeModeBit);
          has_exposure_time = bit(kCtExposureTimeBit);
        }
      }
      at += length;
    }
  }

  std::optional<std::uint32_t> read_exposure(std::uint8_t what, std::string& why) {
    std::uint8_t data[4] = {};
    if (!request(false, what, kCtExposureTimeAbsolute, data, 4, why)) return std::nullopt;
    return static_cast<std::uint32_t>(data[0] | data[1] << 8 | data[2] << 16 | static_cast<std::uint32_t>(data[3]) << 24);
  }
};

Controls::Controls(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Controls::~Controls() = default;

std::unique_ptr<Controls> Controls::find(const std::string& unique_id, std::string& why) {
  // "0x" + location (the rest) + vendor (4) + product (4), in hex.
  if (unique_id.size() < 12 || unique_id.compare(0, 2, "0x") != 0 ||
      unique_id.find_first_not_of("0123456789abcdefABCDEF", 2) != std::string::npos) {
    why = "not a USB camera";
    return nullptr;
  }
  const std::string digits = unique_id.substr(2);
  const auto pid = static_cast<std::uint16_t>(std::strtoul(digits.substr(digits.size() - 4).c_str(), nullptr, 16));
  const auto vid = static_cast<std::uint16_t>(std::strtoul(digits.substr(digits.size() - 8, 4).c_str(), nullptr, 16));
  const auto location = static_cast<std::uint32_t>(std::strtoul(digits.substr(0, digits.size() - 8).c_str(), nullptr, 16));

  io_iterator_t iterator = 0;
  if (IOServiceGetMatchingServices(MACH_PORT_NULL, IOServiceMatching(kIOUSBDeviceClassName), &iterator) != KERN_SUCCESS) {
    why = "can't list the USB devices";
    return nullptr;
  }
  std::unique_ptr<Impl> found;
  for (io_service_t service; found == nullptr && (service = IOIteratorNext(iterator)) != 0;) {
    IOCFPlugInInterface** plug = nullptr;
    SInt32 score = 0;
    if (IOCreatePlugInInterfaceForService(service, kIOUSBDeviceUserClientTypeID, kIOCFPlugInInterfaceID, &plug, &score) == kIOReturnSuccess && plug) {
      IOUSBDeviceInterface942** device = nullptr;
      (*plug)->QueryInterface(plug, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID942), reinterpret_cast<LPVOID*>(&device));
      IODestroyPlugInInterface(plug);
      if (device) {
        UInt16 v = 0, p = 0;
        UInt32 l = 0;
        (*device)->GetDeviceVendor(device, &v);
        (*device)->GetDeviceProduct(device, &p);
        (*device)->GetLocationID(device, &l);
        if (v == vid && p == pid && l == location) {
          found = std::make_unique<Impl>();
          found->device = device;
        } else {
          (*device)->Release(device);
        }
      }
    }
    IOObjectRelease(service);
  }
  IOObjectRelease(iterator);
  if (!found) {
    why = "the USB device was not found";
    return nullptr;
  }
  found->read_descriptors();
  if (found->interface_number < 0 || found->camera_unit < 0) {
    why = "the camera has no video control interface with a camera terminal";
    return nullptr;
  }
  return std::unique_ptr<Controls>(new Controls(std::move(found)));
}

std::optional<std::pair<double, double>> Controls::exposure_range_ms() {
  if (!impl_->has_exposure_time || !impl_->has_ae_mode) return std::nullopt;
  std::string why;
  const auto lo = impl_->read_exposure(kGetMin, why);
  const auto hi = impl_->read_exposure(kGetMax, why);
  if (!lo || !hi || *hi == 0) return std::nullopt;
  return std::make_pair(std::max<double>(*lo, 1) * kUnitMs, static_cast<double>(*hi) * kUnitMs);
}

bool Controls::set_exposure_ms(double ms, std::string& why) {
  const auto range = exposure_range_ms();
  if (!range) {
    why = "the camera has no exposure control";
    return false;
  }
  std::uint8_t mode = kAeManual;
  if (!impl_->request(true, kSetCur, kCtAeModeControl, &mode, 1, why)) return false;
  const auto units = static_cast<std::uint32_t>(std::lround(std::clamp(ms, range->first, range->second) / kUnitMs));
  std::uint8_t data[4] = {static_cast<std::uint8_t>(units), static_cast<std::uint8_t>(units >> 8), static_cast<std::uint8_t>(units >> 16),
                          static_cast<std::uint8_t>(units >> 24)};
  return impl_->request(true, kSetCur, kCtExposureTimeAbsolute, data, 4, why);
}

std::optional<double> Controls::exposure_ms() {
  std::string why;
  const auto v = impl_->read_exposure(kGetCur, why);
  if (!v) return std::nullopt;
  return static_cast<double>(*v) * kUnitMs;
}

}  // namespace oi::standard_camera::uvc
