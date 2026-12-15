// The standard cameras on macOS (camera_standard.hpp): AVFoundation. The format and frame duration are the camera's own, set once it is in the session; frames carry the capture clock's time, and luminance comes straight from the system's
// YUV planes, so nothing is converted unless color was asked for.
#include "camera_standard.hpp"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <limits>
#include <stdexcept>

#include "camera_permission.hpp"
#include "camera_uvc_mac.hpp"
#include "openiris/clock.hpp"

namespace oi::standard_camera {

namespace {

constexpr std::size_t kQueue = 8;  // frames waiting for next(): about a quarter of a second at 30 Hz

NSArray<AVCaptureDevice*>* sorted_devices() {
  NSMutableArray<AVCaptureDeviceType>* types = [NSMutableArray arrayWithObject:AVCaptureDeviceTypeBuiltInWideAngleCamera];
  if (@available(macOS 14.0, *)) {
    [types addObject:AVCaptureDeviceTypeExternal];
  } else {
    [types addObject:@"AVCaptureDeviceTypeExternalUnknown"];
  }
  AVCaptureDeviceDiscoverySession* found = [AVCaptureDeviceDiscoverySession discoverySessionWithDeviceTypes:types
                                                                                                  mediaType:AVMediaTypeVideo
                                                                                                   position:AVCaptureDevicePositionUnspecified];
  return [found.devices sortedArrayUsingComparator:^NSComparisonResult(AVCaptureDevice* a, AVCaptureDevice* b) {
    return [a.uniqueID compare:b.uniqueID];
  }];
}

std::string text_of(NSString* s) { return s ? std::string(s.UTF8String) : std::string(); }

std::vector<Format> formats_of(AVCaptureDevice* device) {
  std::vector<Format> out;
  for (AVCaptureDeviceFormat* f in device.formats) {
    const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(f.formatDescription);
    double lo = 1e9, hi = 0;
    for (AVFrameRateRange* r in f.videoSupportedFrameRateRanges) {
      lo = std::min(lo, r.minFrameRate);
      hi = std::max(hi, r.maxFrameRate);
    }
    if (hi <= 0) continue;
    auto it = std::find_if(out.begin(), out.end(), [&](const Format& g) { return g.width == d.width && g.height == d.height; });
    if (it == out.end()) {
      out.push_back({d.width, d.height, lo, hi});
    } else {
      it->min_rate = std::min(it->min_rate, lo);
      it->max_rate = std::max(it->max_rate, hi);
    }
  }
  std::sort(out.begin(), out.end(), [](const Format& a, const Format& b) {
    return a.width != b.width ? a.width < b.width : a.height < b.height;
  });
  return out;
}

class MacCapture;

}  // namespace
}  // namespace oi::standard_camera

// What the system calls with each frame, on its own queue.
@interface OiFrameSink : NSObject <AVCaptureVideoDataOutputSampleBufferDelegate>
@property(nonatomic) oi::standard_camera::MacCapture* owner;
@end

namespace oi::standard_camera {
namespace {

class MacCapture : public Capture {
 public:
  MacCapture(AVCaptureDevice* device, int width, int height, double rate, bool color) : color_(color) {
    name_ = text_of(device.localizedName);
    unique_id_ = text_of(device.uniqueID);
    // The format: the size asked for, else the nearest in area; of the formats at it, one that reaches the rate.
    AVCaptureDeviceFormat* best = nil;
    double best_cost = 1e30;
    for (AVCaptureDeviceFormat* f in device.formats) {
      const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(f.formatDescription);
      double hi = 0;
      for (AVFrameRateRange* r in f.videoSupportedFrameRateRanges) hi = std::max(hi, r.maxFrameRate);
      double cost = std::abs(static_cast<double>(d.width) * d.height - static_cast<double>(width) * height);
      if (hi + 1e-6 < rate) cost += 1e9;  // one that can't reach the rate only if none can
      if (cost < best_cost) {
        best_cost = cost;
        best = f;
      }
    }
    if (!best) throw std::runtime_error("camera \"" + name_ + "\" lists no video format");
    session_ = [[AVCaptureSession alloc] init];
    NSError* error = nil;
    AVCaptureDeviceInput* input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&error];
    if (!input) throw std::runtime_error("can't open camera \"" + name_ + "\": " + text_of(error.localizedDescription));
    if (![session_ canAddInput:input]) throw std::runtime_error("camera \"" + name_ + "\" can't be added to a capture session");
    [session_ addInput:input];
    output_ = [[AVCaptureVideoDataOutput alloc] init];
    const OSType format = color ? kCVPixelFormatType_32BGRA : kCVPixelFormatType_420YpCbCr8BiPlanarFullRange;
    output_.videoSettings = @{(id)kCVPixelBufferPixelFormatTypeKey : @(format)};
    output_.alwaysDiscardsLateVideoFrames = NO;
    sink_ = [[OiFrameSink alloc] init];
    sink_.owner = this;
    queue_ = dispatch_queue_create("openiris.standard-camera", DISPATCH_QUEUE_SERIAL);
    [output_ setSampleBufferDelegate:sink_ queue:queue_];
    if (![session_ canAddOutput:output_]) throw std::runtime_error("camera \"" + name_ + "\" can't give frames to a capture session");
    [session_ addOutput:output_];
    // The format is set once the camera is in the session, and the camera stays locked until the session runs: otherwise the session's own preset
    // puts its format back (what ffmpeg's avfoundation does too).
    if (![device lockForConfiguration:&error]) {
      throw std::runtime_error("can't configure camera \"" + name_ + "\": " + text_of(error.localizedDescription));
    }
    device.activeFormat = best;
    double lo = 1e9, hi = 0;
    for (AVFrameRateRange* r in best.videoSupportedFrameRateRanges) {
      lo = std::min(lo, r.minFrameRate);
      hi = std::max(hi, r.maxFrameRate);
    }
    rate_ = std::clamp(rate, lo, hi);
    const CMTime duration = CMTimeMake(1000, static_cast<int32_t>(std::lround(rate_ * 1000)));
    device.activeVideoMinFrameDuration = duration;
    device.activeVideoMaxFrameDuration = duration;
    const CMVideoDimensions d = CMVideoFormatDescriptionGetDimensions(best.formatDescription);
    width_ = d.width;
    height_ = d.height;

    [session_ startRunning];
    [device unlockForConfiguration];
    // What the camera really sends is known from its first frame: the size the frames have is the one reported, whatever was set.
    std::unique_lock lock(mutex_);
    if (!cv_.wait_for(lock, std::chrono::seconds(5), [&] { return !queue_frames_.empty(); })) {
      lock.unlock();
      [session_ stopRunning];
      [output_ setSampleBufferDelegate:nil queue:nil];
      sink_.owner = nullptr;
      throw std::runtime_error("camera \"" + name_ + "\" sent no frame in 5 s (another program may be using it)");
    }
    width_ = queue_frames_.front().width;
    height_ = queue_frames_.front().height;
  }

  ~MacCapture() override {
    interrupt();
    [session_ stopRunning];
    [output_ setSampleBufferDelegate:nil queue:nil];
    sink_.owner = nullptr;
  }

  bool next(Grabbed& out, double timeout) override {
    std::unique_lock lock(mutex_);
    cv_.wait_for(lock, std::chrono::duration<double>(timeout), [&] { return stop_ || !queue_frames_.empty(); });
    if (queue_frames_.empty()) return false;
    out = std::move(queue_frames_.front());
    queue_frames_.pop_front();
    return true;
  }
  void interrupt() override {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    cv_.notify_all();
  }
  [[nodiscard]] int width() const override { return width_; }
  [[nodiscard]] int height() const override { return height_; }
  [[nodiscard]] double rate() const override { return rate_; }
  /// Manual exposure over USB video class requests (camera_uvc_mac.hpp), for a camera that is a USB device; the built-in camera gives none.
  AppliedExposure set_exposure(double exposure_ms) override {
    std::lock_guard lock(uvc_mutex_);
    if (!uvc_tried_) {
      uvc_tried_ = true;
      uvc_ = uvc::Controls::find(unique_id_, uvc_why_);
    }
    if (!uvc_) return {std::numeric_limits<double>::quiet_NaN(), "no exposure control: " + uvc_why_};
    const double ms = exposure_ms > 0 ? exposure_ms : 1000.0 / rate_;  // 0: as long as the frame rate allows
    std::string why;
    if (!uvc_->set_exposure_ms(ms, why)) return {std::numeric_limits<double>::quiet_NaN(), "exposure not set: " + why};
    const auto now = uvc_->exposure_ms();
    return {now ? *now : std::numeric_limits<double>::quiet_NaN(), {}};
  }
  [[nodiscard]] std::string name() const override { return name_; }
  [[nodiscard]] std::uint64_t dropped() const override { return dropped_.load(); }

  /// On the system's queue.
  void deliver(CMSampleBufferRef buffer) {
    CVImageBufferRef pixels = CMSampleBufferGetImageBuffer(buffer);
    if (!pixels) return;
    Grabbed g;
    g.arrival = now();
    g.time = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(buffer));
    CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
    if (color_) {
      g.width = static_cast<int>(CVPixelBufferGetWidth(pixels));
      g.height = static_cast<int>(CVPixelBufferGetHeight(pixels));
      g.channels = 4;
      const auto* base = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddress(pixels));
      const std::size_t stride = CVPixelBufferGetBytesPerRow(pixels), row = static_cast<std::size_t>(g.width) * 4;
      g.pixels.resize(row * static_cast<std::size_t>(g.height));
      for (int y = 0; y < g.height; ++y) std::memcpy(g.pixels.data() + y * row, base + y * stride, row);
    } else {
      g.width = static_cast<int>(CVPixelBufferGetWidthOfPlane(pixels, 0));
      g.height = static_cast<int>(CVPixelBufferGetHeightOfPlane(pixels, 0));
      const auto* base = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(pixels, 0));
      const std::size_t stride = CVPixelBufferGetBytesPerRowOfPlane(pixels, 0), row = static_cast<std::size_t>(g.width);
      g.pixels.resize(row * static_cast<std::size_t>(g.height));
      for (int y = 0; y < g.height; ++y) std::memcpy(g.pixels.data() + y * row, base + y * stride, row);
    }
    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
    {
      std::lock_guard lock(mutex_);
      g.number = count_++;
      if (queue_frames_.size() >= kQueue) {
        queue_frames_.pop_front();
        ++dropped_;
      }
      queue_frames_.push_back(std::move(g));
    }
    cv_.notify_one();
  }

 private:
  bool color_;
  std::string name_;
  std::string unique_id_;
  std::mutex uvc_mutex_;
  bool uvc_tried_ = false;
  std::string uvc_why_;
  std::unique_ptr<uvc::Controls> uvc_;
  int width_ = 0, height_ = 0;
  double rate_ = 30;
  AVCaptureSession* session_ = nil;
  AVCaptureVideoDataOutput* output_ = nil;
  OiFrameSink* sink_ = nil;
  dispatch_queue_t queue_ = nil;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<Grabbed> queue_frames_;
  std::uint64_t count_ = 0;
  std::atomic<std::uint64_t> dropped_{0};
  bool stop_ = false;
};

}  // namespace

std::vector<Device> list() {
  std::vector<Device> out;
  @autoreleasepool {
    for (AVCaptureDevice* d in sorted_devices()) out.push_back({text_of(d.localizedName), text_of(d.uniqueID), formats_of(d)});
  }
  return out;
}

std::unique_ptr<Capture> open(int index, int width, int height, double rate, bool color) {
  // The first time, macOS asks the person and opens nothing until they answer: wait for that (this runs on the engine's start worker).
  if (const auto why = wait_for_camera_permission(); !why.empty()) throw std::runtime_error(why);
  @autoreleasepool {
    NSArray<AVCaptureDevice*>* devices = sorted_devices();
    if (index < 0 || index >= static_cast<int>(devices.count)) {
      throw std::runtime_error("no camera " + std::to_string(index) + " (this computer has " + std::to_string(devices.count) + ")");
    }
    return std::make_unique<MacCapture>(devices[static_cast<NSUInteger>(index)], width, height, rate, color);
  }
}

}  // namespace oi::standard_camera

@implementation OiFrameSink
- (void)captureOutput:(AVCaptureOutput*)output didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer fromConnection:(AVCaptureConnection*)connection {
  if (self.owner) self.owner->deliver(sampleBuffer);
}
@end
