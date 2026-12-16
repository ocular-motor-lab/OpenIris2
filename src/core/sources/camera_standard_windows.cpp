// The standard cameras on Windows (camera_standard.hpp): Media Foundation. The device's own format and frame rate are set on its media source and
// kept (its automatic exposure may not lower the rate while it is open); a source reader delivers the frames, each with the sample's time, which is
// when the system captured it. Luminance is the format's own Y plane or Y bytes (NV12, YUY2 and the like), so nothing is converted unless the
// format is compressed (MJPEG: decoded) or color was asked for (converted to BGRA). The system never makes up frames: no frame-rate conversion.
// A camera that the USB connection hasn't the bandwidth for, beside the cameras already streaming on it, is opened again in MJPEG. The exposure is
// set through the camera control Windows gives (IAMCameraControl), in powers of two of a second, and the camera gets its own back at close.
#include "camera_standard.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// The Windows headers, in this order.
#include <objbase.h>
#include <ks.h>
#include <ksmedia.h>
#include <ksproxy.h>
#include <strmif.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>

#include "openiris/clock.hpp"
#include "openiris/log.hpp"

#ifndef ERROR_CAMERA_INSUFFICIENT_BANDWIDTH
#define ERROR_CAMERA_INSUFFICIENT_BANDWIDTH 6351L  // winerror.h of recent SDKs
#endif

using Microsoft::WRL::ComPtr;

namespace oi::standard_camera {

namespace {

constexpr std::size_t kQueue = 8;  // frames waiting for next(): about a quarter of a second at 30 Hz

/// Media Foundation, started once for the process and never shut down (its count is shared with whatever else in the process uses it). The
/// multithreaded apartment is kept for the process too, so that a thread that never set up COM (the engine's, the reader's) may use the camera's
/// objects.
void start_media_foundation() {
  static const HRESULT started = [] {
    CO_MTA_USAGE_COOKIE cookie{};
    CoIncrementMTAUsage(&cookie);
    return MFStartup(MF_VERSION, MFSTARTUP_LITE);
  }();
  if (FAILED(started)) throw std::runtime_error("Media Foundation did not start on this computer, so it has no standard cameras");
}

/// COM on this thread for the time of a call: the multithreaded apartment, or the thread's own if it already has one.
class ComOnThisThread {
 public:
  ComOnThisThread() : hr_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
  ~ComOnThisThread() {
    if (SUCCEEDED(hr_)) CoUninitialize();
  }
  ComOnThisThread(const ComOnThisThread&) = delete;
  ComOnThisThread& operator=(const ComOnThisThread&) = delete;

 private:
  HRESULT hr_;
};

std::string utf8(const wchar_t* s, int n = -1) {
  if (!s) return {};
  const int size = WideCharToMultiByte(CP_UTF8, 0, s, n, nullptr, 0, nullptr, nullptr);
  if (size <= 0) return {};
  std::string out(static_cast<std::size_t>(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, s, n, out.data(), size, nullptr, nullptr);
  if (n < 0 && !out.empty() && out.back() == '\0') out.pop_back();
  return out;
}

std::string string_attribute(IMFAttributes* a, const GUID& key) {
  wchar_t* value = nullptr;
  UINT32 length = 0;
  if (FAILED(a->GetAllocatedString(key, &value, &length))) return {};
  std::string out = utf8(value, static_cast<int>(length));
  CoTaskMemFree(value);
  return out;
}

/// What a failure means, for people: the cases a person can act on are said in words, the rest by the system's message and its code.
std::string why(HRESULT hr) {
  switch (hr) {
    case E_ACCESSDENIED:
      return "Windows denies this program the camera: allow it in Settings > Privacy & security > Camera (\"Camera access\" and \"Let desktop "
             "apps access your camera\")";
    case MF_E_HW_MFT_FAILED_START_STREAMING:
    case HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION):
    case HRESULT_FROM_WIN32(ERROR_BUSY):
      return "another program is using it";
    case MF_E_VIDEO_RECORDING_DEVICE_INVALIDATED:
    case HRESULT_FROM_WIN32(ERROR_DEVICE_NOT_CONNECTED):
      return "the camera was disconnected";
    case MF_E_VIDEO_RECORDING_DEVICE_PREEMPTED:
      return "another program took the camera";
    case HRESULT_FROM_WIN32(ERROR_CAMERA_INSUFFICIENT_BANDWIDTH):
      return "its USB connection hasn't the bandwidth for it beside the cameras already streaming there (a hub shares one): plug it into another "
             "USB port, not on the same hub, or ask for a smaller size or a lower rate";
    default:
      break;
  }
  char code[16];
  std::snprintf(code, sizeof code, "0x%08lX", static_cast<unsigned long>(hr));
  // The system's messages, and Media Foundation's own (in mferror.dll, not the system's table).
  static const HMODULE mf_messages = LoadLibraryExW(L"mferror.dll", nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
  wchar_t* text = nullptr;
  DWORD n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                           static_cast<DWORD>(hr), 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
  if (n == 0 && mf_messages) {
    n = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, mf_messages,
                       static_cast<DWORD>(hr), 0, reinterpret_cast<wchar_t*>(&text), 0, nullptr);
  }
  std::string message = n ? utf8(text, static_cast<int>(n)) : std::string();
  if (text) LocalFree(text);
  while (!message.empty() && (message.back() == '\n' || message.back() == '\r' || message.back() == ' ' || message.back() == '.')) message.pop_back();
  return message.empty() ? std::string("error ") + code : message + " (" + code + ")";
}

// The formats whose frames are read as they come, and how: luminance is the Y plane (planar), every other byte (YUYV, UYVY), or computed from
// RGB; color (BGRA) is RGB's own bytes.
enum class Layout { Planar, Yuyv, Uyvy, Rgb24, Rgb32, Other };

GUID fourcc(const char (&c)[5]) {
  GUID g = MFVideoFormat_Base;
  g.Data1 = static_cast<DWORD>(static_cast<unsigned char>(c[0])) | static_cast<DWORD>(static_cast<unsigned char>(c[1])) << 8 |
            static_cast<DWORD>(static_cast<unsigned char>(c[2])) << 16 | static_cast<DWORD>(static_cast<unsigned char>(c[3])) << 24;
  return g;
}

Layout layout_of(const GUID& subtype) {
  if (subtype == MFVideoFormat_NV12 || subtype == MFVideoFormat_I420 || subtype == MFVideoFormat_IYUV || subtype == MFVideoFormat_YV12 ||
      subtype == MFVideoFormat_L8 || subtype == fourcc("Y800") || subtype == fourcc("GREY") || subtype == fourcc("Y8  ")) {
    return Layout::Planar;  // the Y plane first, a byte a pixel
  }
  if (subtype == MFVideoFormat_YUY2) return Layout::Yuyv;
  if (subtype == MFVideoFormat_UYVY) return Layout::Uyvy;
  if (subtype == MFVideoFormat_RGB24) return Layout::Rgb24;
  if (subtype == MFVideoFormat_RGB32) return Layout::Rgb32;
  return Layout::Other;
}

int bytes_per_pixel(Layout layout) {
  switch (layout) {
    case Layout::Yuyv:
    case Layout::Uyvy:
      return 2;
    case Layout::Rgb24:
      return 3;
    case Layout::Rgb32:
      return 4;
    default:
      return 1;
  }
}

bool is_rgb(Layout layout) { return layout == Layout::Rgb24 || layout == Layout::Rgb32; }

/// A format this backend gives frames of: one read as it comes, or MJPEG, which the system decodes.
bool usable(const GUID& subtype) { return layout_of(subtype) != Layout::Other || subtype == MFVideoFormat_MJPG; }

/// Whether frames of this format are read as they come (else the system decodes or converts them first).
bool as_it_comes(const GUID& subtype, bool color) {
  const Layout layout = layout_of(subtype);
  return color ? is_rgb(layout) : layout != Layout::Other;
}

double rate_of(IMFMediaType* t, const GUID& key) {
  UINT32 num = 0, den = 0;
  if (FAILED(MFGetAttributeRatio(t, key, &num, &den)) || den == 0) return 0;
  return static_cast<double>(num) / den;
}

/// One native format of a device, as the system lists it.
struct Native {
  ComPtr<IMFMediaType> type;
  GUID subtype{};
  int width = 0, height = 0;
  double rate = 0;                    // its own (MF_MT_FRAME_RATE)
  double min_rate = 0, max_rate = 0;  // its range, where it says one; else its own rate
};

std::vector<Native> natives_of(IMFMediaTypeHandler* handler) {
  std::vector<Native> out;
  DWORD n = 0;
  if (FAILED(handler->GetMediaTypeCount(&n))) return out;
  for (DWORD i = 0; i < n; ++i) {
    Native f;
    if (FAILED(handler->GetMediaTypeByIndex(i, &f.type))) continue;
    if (FAILED(f.type->GetGUID(MF_MT_SUBTYPE, &f.subtype)) || !usable(f.subtype)) continue;
    UINT32 w = 0, h = 0;
    if (FAILED(MFGetAttributeSize(f.type.Get(), MF_MT_FRAME_SIZE, &w, &h)) || w == 0 || h == 0) continue;
    f.width = static_cast<int>(w);
    f.height = static_cast<int>(h);
    f.rate = rate_of(f.type.Get(), MF_MT_FRAME_RATE);
    const double lo = rate_of(f.type.Get(), MF_MT_FRAME_RATE_RANGE_MIN), hi = rate_of(f.type.Get(), MF_MT_FRAME_RATE_RANGE_MAX);
    f.min_rate = lo > 0 ? std::min(lo, f.rate > 0 ? f.rate : lo) : f.rate;
    f.max_rate = std::max(hi, f.rate);
    if (f.max_rate <= 0) continue;
    if (f.min_rate <= 0) f.min_rate = f.max_rate;
    out.push_back(std::move(f));
  }
  return out;
}

/// The video stream's type handler of an activated device.
ComPtr<IMFMediaTypeHandler> video_handler(IMFMediaSource* source) {
  ComPtr<IMFPresentationDescriptor> pd;
  if (FAILED(source->CreatePresentationDescriptor(&pd))) return nullptr;
  DWORD count = 0;
  pd->GetStreamDescriptorCount(&count);
  for (DWORD i = 0; i < count; ++i) {
    BOOL selected = FALSE;
    ComPtr<IMFStreamDescriptor> sd;
    if (FAILED(pd->GetStreamDescriptorByIndex(i, &selected, &sd))) continue;
    ComPtr<IMFMediaTypeHandler> handler;
    GUID major{};
    if (FAILED(sd->GetMediaTypeHandler(&handler)) || FAILED(handler->GetMajorType(&major)) || major != MFMediaType_Video) continue;
    return handler;
  }
  return nullptr;
}

struct Found {
  std::string name, id;
  ComPtr<IMFActivate> activate;
};

/// The video capture devices, in a stable order: by the system's own id (the device's symbolic link).
std::vector<Found> found_devices() {
  std::vector<Found> out;
  ComPtr<IMFAttributes> query;
  if (FAILED(MFCreateAttributes(&query, 1))) return out;
  query->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
  IMFActivate** devices = nullptr;
  UINT32 count = 0;
  if (FAILED(MFEnumDeviceSources(query.Get(), &devices, &count))) return out;
  for (UINT32 i = 0; i < count; ++i) {
    Found f;
    f.activate.Attach(devices[i]);  // owns the reference the list gave
    f.name = string_attribute(f.activate.Get(), MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME);
    f.id = string_attribute(f.activate.Get(), MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK);
    out.push_back(std::move(f));
  }
  CoTaskMemFree(devices);
  std::stable_sort(out.begin(), out.end(), [](const Found& a, const Found& b) { return a.id < b.id; });
  return out;
}

/// A device's formats: its sizes, each with the lowest and highest rate it gives there. Reading them opens the device for a moment, so they are
/// kept for the process (a device's formats don't change; another device has another id). A device that can't be opened now is listed without
/// formats, and asked again next time.
std::vector<Format> formats_of(const Found& device) {
  static std::mutex mutex;
  static std::map<std::string, std::vector<Format>> known;
  {
    std::lock_guard lock(mutex);
    if (const auto it = known.find(device.id); it != known.end()) return it->second;
  }
  ComPtr<IMFMediaSource> source;
  if (FAILED(device.activate->ActivateObject(IID_PPV_ARGS(&source)))) return {};
  std::vector<Format> out;
  if (const auto handler = video_handler(source.Get())) {
    for (const Native& f : natives_of(handler.Get())) {
      auto it = std::find_if(out.begin(), out.end(), [&](const Format& g) { return g.width == f.width && g.height == f.height; });
      if (it == out.end()) {
        out.push_back({f.width, f.height, f.min_rate, f.max_rate});
      } else {
        it->min_rate = std::min(it->min_rate, f.min_rate);
        it->max_rate = std::max(it->max_rate, f.max_rate);
      }
    }
  }
  source->Shutdown();
  device.activate->ShutdownObject();
  std::sort(out.begin(), out.end(), [](const Format& a, const Format& b) { return a.width != b.width ? a.width < b.width : a.height < b.height; });
  if (!out.empty()) {
    std::lock_guard lock(mutex);
    known[device.id] = out;
  }
  return out;
}

/// A UVC camera's auto-exposure priority (a kernel-streaming camera control): whether its automatic exposure may lower the frame rate (1) or the
/// rate is kept and the exposure fits in it (0). Empty where the camera has no such control.
std::optional<LONG> exposure_priority(IMFMediaSource* source) {
  ComPtr<IKsControl> ks;
  if (FAILED(source->QueryInterface(IID_PPV_ARGS(&ks)))) return std::nullopt;
  KSPROPERTY_CAMERACONTROL_S p{};
  p.Property.Set = PROPSETID_VIDCAP_CAMERACONTROL;
  p.Property.Id = KSPROPERTY_CAMERACONTROL_AUTO_EXPOSURE_PRIORITY;
  p.Property.Flags = KSPROPERTY_TYPE_GET;
  ULONG returned = 0;
  if (FAILED(ks->KsProperty(&p.Property, sizeof p, &p, sizeof p, &returned))) return std::nullopt;
  return p.Value;
}

bool set_exposure_priority(IMFMediaSource* source, LONG value) {
  ComPtr<IKsControl> ks;
  if (FAILED(source->QueryInterface(IID_PPV_ARGS(&ks)))) return false;
  KSPROPERTY_CAMERACONTROL_S p{};
  p.Property.Set = PROPSETID_VIDCAP_CAMERACONTROL;
  p.Property.Id = KSPROPERTY_CAMERACONTROL_AUTO_EXPOSURE_PRIORITY;
  p.Property.Flags = KSPROPERTY_TYPE_SET;
  p.Value = value;
  p.Flags = KSPROPERTY_CAMERACONTROL_FLAGS_MANUAL;
  ULONG returned = 0;
  return SUCCEEDED(ks->KsProperty(&p.Property, sizeof p, &p, sizeof p, &returned));
}

/// The frames' format, as the reader gives them.
struct FrameFormat {
  GUID subtype{};
  int width = 0, height = 0;
  LONG stride = 0;     // bytes from a row to the next, negative for a bottom-up image: where the buffer doesn't say its own
  bool color = false;  // BGRA out; else luminance
};

/// What the reader's callback and the capture share: the reader calls back on its own threads, possibly after the capture began to close.
struct Shared {
  std::mutex mutex;
  std::condition_variable cv;
  std::deque<Grabbed> frames;
  std::uint64_t count = 0;
  std::atomic<std::uint64_t> dropped{0};
  bool stop = false;
  bool flushed = false;
  HRESULT failed = S_OK;  // the reader's error, if it had one: it reads no more
  bool ended = false;
  ComPtr<IMFSourceReader> reader;  // to ask for the next frame; released when the capture closes
  FrameFormat format;              // changes when the reader says so
};

/// The reader's current output format.
FrameFormat output_format(IMFSourceReader* reader, bool color) {
  FrameFormat f;
  f.color = color;
  ComPtr<IMFMediaType> t;
  if (!reader || FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &t))) return f;
  t->GetGUID(MF_MT_SUBTYPE, &f.subtype);
  UINT32 w = 0, h = 0;
  MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &w, &h);
  f.width = static_cast<int>(w);
  f.height = static_cast<int>(h);
  UINT32 stride = 0;
  if (SUCCEEDED(t->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) {
    f.stride = static_cast<LONG>(stride);
  } else {
    // Unsaid: RGB is bottom-up, YUV top-down (Media Foundation's rule).
    const Layout layout = layout_of(f.subtype);
    f.stride = static_cast<LONG>(w) * bytes_per_pixel(layout) * (is_rgb(layout) ? -1 : 1);
  }
  return f;
}

/// Copies a frame's pixels out: luminance (a byte a pixel) or BGRA. False when the buffer is not what its format says.
bool copy_pixels(const FrameFormat& f, const BYTE* row0, LONG pitch, std::size_t length, const BYTE* start, Grabbed& g) {
  g.width = f.width;
  g.height = f.height;
  if (g.width <= 0 || g.height <= 0) return false;
  const Layout layout = layout_of(f.subtype);
  if (layout == Layout::Other || (f.color && !is_rgb(layout))) return false;
  const std::size_t bytes_per_row = static_cast<std::size_t>(g.width) * bytes_per_pixel(layout);
  // Every row read must be in the buffer (a row's pitch can be negative: a bottom-up image).
  const BYTE* last = row0 + static_cast<std::ptrdiff_t>(pitch) * (g.height - 1);
  const BYTE* lowest = std::min(row0, last);
  const BYTE* highest = std::max(row0, last) + bytes_per_row;
  if (std::abs(pitch) < static_cast<LONG>(bytes_per_row) || lowest < start || highest > start + length) return false;
  g.channels = f.color ? 4 : 1;
  const std::size_t out_row = static_cast<std::size_t>(g.width) * g.channels;
  g.pixels.resize(out_row * static_cast<std::size_t>(g.height));
  for (int y = 0; y < g.height; ++y) {
    const BYTE* in = row0 + static_cast<std::ptrdiff_t>(pitch) * y;
    std::uint8_t* out = g.pixels.data() + out_row * static_cast<std::size_t>(y);
    switch (layout) {
      case Layout::Planar:
        std::memcpy(out, in, out_row);
        break;
      case Layout::Yuyv:
      case Layout::Uyvy: {
        const int at = layout == Layout::Yuyv ? 0 : 1;  // the Y of each pixel: every other byte
        for (int x = 0; x < g.width; ++x) out[x] = in[2 * x + at];
        break;
      }
      default: {  // RGB24 or RGB32: B, G, R (and a byte that is not alpha)
        const int step = bytes_per_pixel(layout);
        for (int x = 0; x < g.width; ++x, in += step) {
          if (f.color) {
            out[4 * x] = in[0];
            out[4 * x + 1] = in[1];
            out[4 * x + 2] = in[2];
            out[4 * x + 3] = 255;
          } else {
            out[x] = static_cast<std::uint8_t>((29 * in[0] + 150 * in[1] + 77 * in[2] + 128) >> 8);  // BT.601 luma
          }
        }
        break;
      }
    }
  }
  return true;
}

/// Takes a sample's frame: false when it can't be read.
bool take(const FrameFormat& f, IMFSample* sample, Grabbed& g) {
  ComPtr<IMFMediaBuffer> buffer;
  if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) return false;
  ComPtr<IMF2DBuffer2> two_d;
  if (SUCCEEDED(buffer.As(&two_d))) {
    BYTE* row0 = nullptr;
    BYTE* start = nullptr;
    LONG pitch = 0;
    DWORD length = 0;
    if (SUCCEEDED(two_d->Lock2DSize(MF2DBuffer_LockFlags_Read, &row0, &pitch, &start, &length))) {
      const bool ok = copy_pixels(f, row0, pitch, length, start, g);
      two_d->Unlock2D();
      return ok;
    }
  }
  BYTE* data = nullptr;
  DWORD length = 0;
  if (FAILED(buffer->Lock(&data, nullptr, &length))) return false;
  const LONG pitch = f.stride;
  const BYTE* row0 = pitch < 0 ? data + static_cast<std::ptrdiff_t>(-pitch) * (f.height - 1) : data;
  const bool ok = copy_pixels(f, row0, pitch, length, data, g);
  buffer->Unlock();
  return ok;
}

/// The source reader's callback: each frame is copied out, queued (a full queue drops its oldest), and the next one asked for.
class Callback : public IMFSourceReaderCallback {
 public:
  Callback(std::shared_ptr<Shared> s, bool color) : shared_(std::move(s)), color_(color) {}

  STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
    if (!out) return E_POINTER;
    if (iid == __uuidof(IUnknown) || iid == __uuidof(IMFSourceReaderCallback)) {
      *out = static_cast<IMFSourceReaderCallback*>(this);
      AddRef();
      return S_OK;
    }
    *out = nullptr;
    return E_NOINTERFACE;
  }
  STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
  STDMETHODIMP_(ULONG) Release() override {
    const ULONG left = --refs_;
    if (left == 0) delete this;
    return left;
  }

  STDMETHODIMP OnReadSample(HRESULT status, DWORD, DWORD flags, LONGLONG, IMFSample* sample) override {
    Shared& s = *shared_;
    const double arrival = now();
    FrameFormat format;
    {
      std::lock_guard lock(s.mutex);
      if (FAILED(status)) {
        s.failed = status;
      } else if (flags & MF_SOURCE_READERF_ERROR) {
        s.failed = E_FAIL;
      } else if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        s.ended = true;
      }
      if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) s.format = output_format(s.reader.Get(), color_);
      format = s.format;
    }
    Grabbed g;
    const bool got = sample && SUCCEEDED(status) && take(format, sample, g);
    ComPtr<IMFSourceReader> again;
    {
      std::lock_guard lock(s.mutex);
      if (got) {
        LONGLONG time = 0;
        g.time = SUCCEEDED(sample->GetSampleTime(&time)) ? static_cast<double>(time) * 1e-7 : arrival;  // 100 ns units
        g.arrival = arrival;
        g.number = s.count++;
        if (s.frames.size() >= kQueue) {
          s.frames.pop_front();
          ++s.dropped;
        }
        s.frames.push_back(std::move(g));
      }
      if (!s.stop && SUCCEEDED(s.failed) && !s.ended) again = s.reader;
    }
    s.cv.notify_all();
    // The next frame, asked for outside the lock: the reader may answer on any thread.
    if (again && FAILED(again->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, nullptr, nullptr, nullptr))) {
      {
        std::lock_guard lock(s.mutex);
        if (!s.stop) s.failed = E_FAIL;
      }
      s.cv.notify_all();
    }
    return S_OK;
  }
  STDMETHODIMP OnFlush(DWORD) override {
    {
      std::lock_guard lock(shared_->mutex);
      shared_->flushed = true;
    }
    shared_->cv.notify_all();
    return S_OK;
  }
  STDMETHODIMP OnEvent(DWORD, IMFMediaEvent*) override { return S_OK; }

 private:
  virtual ~Callback() = default;
  std::shared_ptr<Shared> shared_;
  bool color_;
  std::atomic<ULONG> refs_{1};
};

/// What Windows says when a USB connection hasn't the bandwidth for one more camera.
constexpr HRESULT kNoBandwidth = HRESULT_FROM_WIN32(ERROR_CAMERA_INSUFFICIENT_BANDWIDTH);

/// A camera that failed for want of USB bandwidth in a format it has in MJPEG too: it is opened again in that.
struct NoBandwidth : std::runtime_error {
  using std::runtime_error::runtime_error;
};

class WindowsCapture : public Capture {
 public:
  WindowsCapture(const Found& device, int width, int height, double rate, bool color) : name_(device.name) {
    activate(device);
    try {
      configure(width, height, rate, color, false);
    } catch (const NoBandwidth&) {
      // Uncompressed frames need far more bandwidth than MJPEG: the same size and rate in MJPEG, from a fresh start of the device.
      close();
      device.activate->ShutdownObject();
      shared_ = std::make_shared<Shared>();
      callback_.Reset();
      activate(device);
      try {
        configure(width, height, rate, color, true);
      } catch (...) {
        close();
        throw;
      }
      char what[64];
      std::snprintf(what, sizeof what, "%d x %d at %.4g Hz", width_, height_, rate_);
      log_warning("cameras", "camera \"" + name_ + "\": its USB connection hasn't the bandwidth for its uncompressed frames beside the cameras "
                             "already streaming there, so it is opened in MJPEG (" + what + ")");
    } catch (...) {
      close();
      throw;
    }
  }

  ~WindowsCapture() override { close(); }

  bool next(Grabbed& out, double timeout) override {
    std::unique_lock lock(shared_->mutex);
    shared_->cv.wait_for(lock, std::chrono::duration<double>(timeout),
                         [&] { return shared_->stop || !shared_->frames.empty() || FAILED(shared_->failed) || shared_->ended; });
    if (!shared_->frames.empty()) {
      out = std::move(shared_->frames.front());
      shared_->frames.pop_front();
      return true;
    }
    if (!shared_->stop && FAILED(shared_->failed)) throw std::runtime_error("camera \"" + name_ + "\" stopped: " + why(shared_->failed));
    if (!shared_->stop && shared_->ended) throw std::runtime_error("camera \"" + name_ + "\" stopped: the system ended its stream");
    return false;
  }
  void interrupt() override {
    {
      std::lock_guard lock(shared_->mutex);
      shared_->stop = true;
    }
    shared_->cv.notify_all();
  }
  [[nodiscard]] int width() const override { return width_; }
  [[nodiscard]] int height() const override { return height_; }
  [[nodiscard]] double rate() const override { return rate_; }
  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::uint64_t dropped() const override { return shared_->dropped.load(); }
  /// Manual exposure through the camera control (IAMCameraControl), which Windows gives in powers of two of a second (2^n s, n in the camera's
  /// range): 0 is the longest within a frame; a time asked is the nearest power, but not past a frame when the time fits in one (a longer exposure
  /// lowers the rate). The exposure reported is the one the camera reads back.
  AppliedExposure set_exposure(double exposure_ms) override {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    ComOnThisThread com;
    std::lock_guard lock(control_mutex_);
    if (!control_) return {kNaN, "no exposure control: " + control_why_};
    const double frame = 1.0 / (rate_ > 0 ? rate_ : 30.0);
    const long within = static_cast<long>(std::floor(std::log2(frame) + 1e-9));  // the longest power of two within a frame
    long n = exposure_ms > 0 ? std::lround(std::log2(exposure_ms / 1000.0)) : within;
    if (exposure_ms > 0 && exposure_ms / 1000.0 <= frame * (1 + 1e-6)) n = std::min(n, within);
    n = std::clamp(n, exposure_min_, exposure_max_);
    if (!saved_exposure_) {
      long value = 0, flags = 0;
      if (SUCCEEDED(control_->Get(CameraControl_Exposure, &value, &flags))) saved_exposure_ = std::pair{value, flags};
    }
    const HRESULT hr = control_->Set(CameraControl_Exposure, n, CameraControl_Flags_Manual);
    if (FAILED(hr)) return {kNaN, "exposure not set: " + why(hr)};
    long value = n, flags = 0;
    if (FAILED(control_->Get(CameraControl_Exposure, &value, &flags))) value = n;
    return {1000.0 * std::ldexp(1.0, static_cast<int>(value)), {}};
  }

 private:
  void activate(const Found& device) {
    const HRESULT hr = device.activate->ActivateObject(IID_PPV_ARGS(&source_));
    if (FAILED(hr)) throw std::runtime_error("can't open camera \"" + name_ + "\": " + why(hr));
  }

  /// `compressed`: only the device's MJPEG formats (after a format failed for want of USB bandwidth).
  void configure(int width, int height, double rate, bool color, bool compressed) {
    const auto handler = video_handler(source_.Get());
    if (!handler) throw std::runtime_error("camera \"" + name_ + "\" has no video stream");
    const auto natives = natives_of(handler.Get());
    // The format: the size asked for, else the nearest in area (one that can't reach the rate only if none can); of those, the one whose own
    // rate is nearest the rate, and then one read as it comes rather than converted, rather than decoded.
    const Native* best = nullptr;
    double best_cost = 1e30, best_off = 1e30;
    int best_rank = 9;
    bool has_mjpeg = false;
    for (const Native& f : natives) {
      has_mjpeg = has_mjpeg || f.subtype == MFVideoFormat_MJPG;
      if (compressed && f.subtype != MFVideoFormat_MJPG) continue;
      double cost = std::abs(static_cast<double>(f.width) * f.height - static_cast<double>(width) * height);
      if (f.max_rate + 1e-6 < rate) cost += 1e9;
      const double off = std::abs(f.rate - rate);
      const int rank = as_it_comes(f.subtype, color) ? 0 : f.subtype == MFVideoFormat_MJPG ? 2 : 1;
      if (cost < best_cost || (cost == best_cost && (off < best_off - 1e-6 || (std::abs(off - best_off) <= 1e-6 && rank < best_rank)))) {
        best = &f;
        best_cost = cost;
        best_off = off;
        best_rank = rank;
      }
    }
    if (!best && compressed) throw std::runtime_error("camera \"" + name_ + "\" sent no frame: " + why(kNoBandwidth));
    if (!best) throw std::runtime_error("camera \"" + name_ + "\" lists no video format this program reads");

    // The device's format, with the frame duration set to the rate (within what the format gives); a format that refuses that rate keeps its own.
    const double want = std::clamp(rate, best->min_rate, best->max_rate);
    ComPtr<IMFMediaType> set;
    HRESULT hr = MFCreateMediaType(&set);
    if (SUCCEEDED(hr)) hr = best->type->CopyAllItems(set.Get());
    if (SUCCEEDED(hr)) {
      UINT32 num = 0, den = 0;
      MFAverageTimePerFrameToFrameRate(static_cast<UINT64>(std::llround(1e7 / want)), &num, &den);
      MFSetAttributeRatio(set.Get(), MF_MT_FRAME_RATE, num, den);
      hr = handler->SetCurrentMediaType(set.Get());
    }
    if (FAILED(hr)) hr = handler->SetCurrentMediaType(best->type.Get());
    if (FAILED(hr)) throw std::runtime_error("can't set camera \"" + name_ + "\"'s format: " + why(hr));
    // The rate is kept: the camera's automatic exposure may not lower it (it fits the exposure in the frame instead), as long as it is open.
    priority_ = exposure_priority(source_.Get());
    if (priority_ && *priority_ != 0 && !set_exposure_priority(source_.Get(), 0)) priority_.reset();
    // The exposure control, where the camera has a manual exposure (set_exposure sets it; close gives the camera its own back).
    {
      std::lock_guard lock(control_mutex_);
      long lo = 0, hi = 0, step = 0, def = 0, caps = 0;
      if (FAILED(source_.As(&control_))) {
        control_why_ = "Windows gives no camera control for it";
      } else if (FAILED(control_->GetRange(CameraControl_Exposure, &lo, &hi, &step, &def, &caps)) || !(caps & CameraControl_Flags_Manual) || lo > hi) {
        control_.Reset();
        control_why_ = "the camera has no manual exposure";
      } else {
        exposure_min_ = lo;
        exposure_max_ = hi;
      }
    }

    // The reader: frames as the device gives them; MJPEG decoded (to NV12 or YUY2, luminance as it comes); color converted to BGRA (RGB32). Only
    // the basic conversion: the advanced one converts the frame rate, making up frames and their times.
    ComPtr<IMFAttributes> attributes;
    MFCreateAttributes(&attributes, 3);
    callback_.Attach(new Callback(shared_, color));
    attributes->SetUnknown(MF_SOURCE_READER_ASYNC_CALLBACK, callback_.Get());
    attributes->SetUINT32(MF_LOW_LATENCY, TRUE);
    const bool convert = !as_it_comes(best->subtype, color);
    if (convert && color) attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    ComPtr<IMFSourceReader> reader;
    hr = MFCreateSourceReaderFromMediaSource(source_.Get(), attributes.Get(), &reader);
    if (FAILED(hr)) throw std::runtime_error("can't read camera \"" + name_ + "\": " + why(hr));
    const auto video = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(video, TRUE);
    if (convert) {
      // The output names the format's size and rate too: with the subtype alone the reader takes any of the device's formats that gives it (the
      // C920's NV12 at 640 x 480 for MJPEG at 1280 x 720).
      ComPtr<IMFMediaType> native;
      hr = reader->GetNativeMediaType(video, static_cast<DWORD>(MF_SOURCE_READER_CURRENT_TYPE_INDEX), &native);
      if (FAILED(hr)) throw std::runtime_error("can't read camera \"" + name_ + "\"'s format: " + why(hr));
      UINT32 w = 0, h = 0, num = 0, den = 0;
      MFGetAttributeSize(native.Get(), MF_MT_FRAME_SIZE, &w, &h);
      MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &num, &den);
      const GUID wanted[] = {color ? MFVideoFormat_RGB32 : MFVideoFormat_NV12, color ? MFVideoFormat_RGB32 : MFVideoFormat_YUY2};
      hr = E_FAIL;
      for (const GUID& subtype : wanted) {
        ComPtr<IMFMediaType> out;
        if (FAILED(MFCreateMediaType(&out))) continue;
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID(MF_MT_SUBTYPE, subtype);
        MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, w, h);
        if (den > 0) MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, num, den);
        hr = reader->SetCurrentMediaType(video, nullptr, out.Get());
        if (SUCCEEDED(hr)) break;
      }
      if (FAILED(hr)) {
        throw std::runtime_error("camera \"" + name_ + "\"'s frames can't be " + (color ? "converted to color" : "decoded") + ": " + why(hr));
      }
    }
    // What the device was set to, as the reader has it: its rate, read back.
    ComPtr<IMFMediaType> current;
    rate_ = SUCCEEDED(reader->GetNativeMediaType(video, static_cast<DWORD>(MF_SOURCE_READER_CURRENT_TYPE_INDEX), &current))
                ? rate_of(current.Get(), MF_MT_FRAME_RATE)
                : 0;
    if (rate_ <= 0) rate_ = want;
    {
      std::lock_guard lock(shared_->mutex);
      shared_->reader = reader;
      shared_->format = output_format(reader.Get(), color);
      width_ = shared_->format.width;
      height_ = shared_->format.height;
    }
    hr = reader->ReadSample(video, 0, nullptr, nullptr, nullptr, nullptr);
    if (FAILED(hr)) throw std::runtime_error("camera \"" + name_ + "\" won't start: " + why(hr));
    // What the camera really sends is known from its first frame: the size the frames have is the one reported, whatever was set.
    std::unique_lock lock(shared_->mutex);
    const bool came = shared_->cv.wait_for(lock, std::chrono::seconds(5),
                                           [&] { return !shared_->frames.empty() || FAILED(shared_->failed) || shared_->ended; });
    if (!shared_->frames.empty()) {
      width_ = shared_->frames.front().width;
      height_ = shared_->frames.front().height;
      return;
    }
    if (shared_->failed == kNoBandwidth && !compressed && has_mjpeg && best->subtype != MFVideoFormat_MJPG) {
      throw NoBandwidth("camera \"" + name_ + "\" sent no frame: " + why(kNoBandwidth));
    }
    if (FAILED(shared_->failed)) throw std::runtime_error("camera \"" + name_ + "\" sent no frame: " + why(shared_->failed));
    if (came) throw std::runtime_error("camera \"" + name_ + "\" stopped before its first frame");
    throw std::runtime_error("camera \"" + name_ + "\" sent no frame in 5 s (another program may be using it)");
  }

  /// Stops the reader and waits (a little) for its last frame; gives the camera back its own exposure priority and exposure, and shuts its source.
  /// The callback may still run after, on what it shares.
  void close() {
    ComPtr<IMFSourceReader> reader;
    {
      std::lock_guard lock(shared_->mutex);
      shared_->stop = true;
      reader = shared_->reader;
    }
    shared_->cv.notify_all();
    if (reader && SUCCEEDED(reader->Flush(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS)))) {
      std::unique_lock lock(shared_->mutex);
      shared_->cv.wait_for(lock, std::chrono::seconds(2), [&] { return shared_->flushed; });
    }
    // Before the reader goes: releasing it shuts the device's source, which then takes no setting.
    if (source_ && priority_) set_exposure_priority(source_.Get(), *priority_);
    priority_.reset();
    {
      std::lock_guard lock(control_mutex_);
      if (control_ && saved_exposure_) control_->Set(CameraControl_Exposure, saved_exposure_->first, saved_exposure_->second);
      control_.Reset();
      saved_exposure_.reset();
    }
    {
      std::lock_guard lock(shared_->mutex);
      shared_->reader.Reset();
    }
    reader.Reset();
    if (source_) source_->Shutdown();
    source_.Reset();
  }

  std::string name_;
  int width_ = 0, height_ = 0;
  double rate_ = 30;
  std::optional<LONG> priority_;  // the camera's own exposure priority, given back at close
  std::mutex control_mutex_;      // set_exposure (the source's thread) and close
  ComPtr<IAMCameraControl> control_;
  std::string control_why_;                         // why there is no control_
  long exposure_min_ = 0, exposure_max_ = 0;        // its range: 2^n s
  std::optional<std::pair<long, long>> saved_exposure_;  // the camera's own (value, flags) before the first set, given back at close
  std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
  ComPtr<IMFMediaSource> source_;
  ComPtr<Callback> callback_;
};

}  // namespace

std::vector<Device> list() {
  start_media_foundation();
  ComOnThisThread com;
  std::vector<Device> out;
  for (const Found& d : found_devices()) out.push_back({d.name, d.id, formats_of(d)});
  return out;
}

std::unique_ptr<Capture> open(int index, int width, int height, double rate, bool color) {
  start_media_foundation();
  ComOnThisThread com;
  const auto devices = found_devices();
  if (index < 0 || index >= static_cast<int>(devices.size())) {
    throw std::runtime_error("no camera " + std::to_string(index) + " (this computer has " + std::to_string(devices.size()) + ")");
  }
  return std::make_unique<WindowsCapture>(devices[static_cast<std::size_t>(index)], width, height, rate, color);
}

}  // namespace oi::standard_camera
