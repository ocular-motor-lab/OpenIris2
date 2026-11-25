// The headset's display for calibration targets (varjo_display.hpp, VARJO-SPEC 11): while targets
// are up, a Varjo session and thread of its own running Varjo's frame loop, Direct3D 11 on the
// graphics card Varjo's compositor uses, one swap chain holding every view side by side, and a
// layer fixed to the head (varjo_SpaceView) submitted on each frame. The target is a white disc with
// a black dot at its center, on black; it's copied into each view where that eye sees it, so no
// shaders.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <Varjo.h>
#include <Varjo_d3d11.h>
#include <Varjo_layers.h>
#include <Varjo_types_layers.h>

#include "varjo_display.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "openiris/log.hpp"
#include "varjo_headset.hpp"

namespace oi::varjo {

namespace {

using Microsoft::WRL::ComPtr;

// Over the applications (their sessions are at 0 unless they set one): Varjo shows a session of
// higher priority on top.
constexpr int32_t kPriority = 100;
// Each view at half the headset's resolution: plenty for a dot, a quarter of the memory.
constexpr int kDivider = 2;
// The target: a white disc this wide (radius, degrees), a black dot at its center.
constexpr double kDiscDeg = 0.4;
constexpr double kDotDeg = 0.1;
constexpr double kPi = 3.14159265358979323846;

// Column-major 4 x 4 matrices, as Varjo's (element [col * 4 + row]).
void multiply(const double* a, const double* b, double* out) {
  for (int c = 0; c < 4; ++c) {
    for (int r = 0; r < 4; ++r) {
      double s = 0;
      for (int k = 0; k < 4; ++k) s += a[k * 4 + r] * b[c * 4 + k];
      out[c * 4 + r] = s;
    }
  }
}

struct V4 {
  double x, y, z, w;
};

V4 apply(const double* m, const V4& p) {
  return {m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12] * p.w, m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13] * p.w,
          m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14] * p.w, m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15] * p.w};
}

// Where the target is in the head's frame, Varjo's axes (x right, y up, z back; meters): on the
// plane square to straight ahead `distance_mm` away, along the Fick angles from the point between
// the eyes; or, far away, as a direction (w = 0).
V4 head_point(double h_deg, double v_deg, double distance_mm) {
  const double h = h_deg * kPi / 180, v = v_deg * kPi / 180;
  if (!std::isfinite(distance_mm)) return {std::cos(v) * std::sin(h), std::sin(v), -std::cos(v) * std::cos(h), 0};
  const double d = distance_mm / 1000.0;
  return {d * std::tan(h), d * std::tan(v) / std::cos(h), -d, 1};
}

bool sees(varjo_Eye eye, TargetEyes eyes) {
  if (eyes == TargetEyes::Both) return true;
  return eyes == TargetEyes::Left ? eye == varjo_Eye_Left : eye == varjo_Eye_Right;
}

std::uint8_t srgb(double linear) {
  const double l = std::clamp(linear, 0.0, 1.0);
  const double s = l <= 0.0031308 ? 12.92 * l : 1.055 * std::pow(l, 1 / 2.4) - 0.055;
  return static_cast<std::uint8_t>(std::lround(s * 255));
}

}  // namespace

struct TargetDisplay::Impl {
  mutable std::mutex mutex;  // target, asked
  ShownTarget target;
  std::uint64_t asked = 0;           // show()s so far: the target's number
  std::atomic<std::uint64_t> drawn{0};  // the number of the target on the last frame submitted
  std::atomic<bool> broken{false};   // it couldn't open: nothing will be drawn
  std::thread thread;
  std::atomic<bool> run{false};
  std::atomic<float> background{0.0f};  // the field behind the target (black until a calibration says otherwise)

  // The rest is the thread's (loop), made anew each time it opens.
  varjo_Session* session = nullptr;
  bool told = false;  // of an error submitting

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  varjo_SwapChain* swapchain = nullptr;
  std::vector<ComPtr<ID3D11Texture2D>> images;  // the swap chain's
  std::vector<ComPtr<ID3D11RenderTargetView>> clears;
  std::vector<varjo_ViewDescription> descriptions;
  std::vector<varjo_LayerMultiProjView> views;
  int width = 0, height = 0;
  std::map<std::pair<int, int>, ComPtr<ID3D11Texture2D>> discs;  // by (disc, dot) radius in pixels
  varjo_LayerMultiProj layer{};

  bool failed(const std::string& what) {
    log_warning("varjo", "calibration targets can't be drawn in the headset: " + what);
    broken = true;
    return false;
  }

  bool create() {
    // The graphics card Varjo's compositor uses.
    const varjo_Luid luid = varjo_D3D11GetLuid(session);
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return failed("no DXGI factory");
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
      DXGI_ADAPTER_DESC1 d{};
      if (SUCCEEDED(adapter->GetDesc1(&d)) && d.AdapterLuid.HighPart == luid.high && d.AdapterLuid.LowPart == luid.low) break;
      adapter.Reset();
    }
    if (FAILED(D3D11CreateDevice(adapter.Get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                 nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
      return failed("no Direct3D 11 device");
    }
    // Every view side by side, two to a row, as Varjo's examples lay them out.
    const int32_t n = varjo_GetViewCount(session);
    if (n <= 0) return failed("Varjo gives no views");
    int x = 0, y = 0, row = 0;
    for (int32_t i = 0; i < n; ++i) {
      const varjo_ViewDescription d = varjo_GetViewDescription(session, i);
      descriptions.push_back(d);
      varjo_LayerMultiProjView v{};
      v.viewport = {nullptr, x, y, d.width / kDivider, d.height / kDivider, 0, 0};
      views.push_back(v);
      x += v.viewport.width;
      row = std::max(row, v.viewport.height);
      width = std::max(width, x);
      height = std::max(height, y + v.viewport.height);
      if (i % 2 == 1) {
        x = 0;
        y += row;
        row = 0;
      }
    }
    varjo_SwapChainConfig2 config{};
    config.textureFormat = varjo_TextureFormat_R8G8B8A8_SRGB;
    config.numberOfTextures = 3;
    config.textureWidth = width;
    config.textureHeight = height;
    config.textureArraySize = 1;
    swapchain = varjo_D3D11CreateSwapChain(session, device.Get(), &config);
    if (swapchain == nullptr || varjo_GetError(session) != varjo_NoError) return failed("no swap chain from Varjo");
    for (auto& v : views) v.viewport.swapChain = swapchain;
    for (int i = 0; i < config.numberOfTextures; ++i) {
      ID3D11Texture2D* t = varjo_ToD3D11Texture(varjo_GetSwapChainImage(swapchain, i));
      if (t == nullptr) return failed("no swap chain image");
      images.emplace_back(t);
      D3D11_RENDER_TARGET_VIEW_DESC rd{};
      rd.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
      rd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
      ComPtr<ID3D11RenderTargetView> rtv;
      if (FAILED(device->CreateRenderTargetView(t, &rd, &rtv))) return failed("no render target view");
      clears.push_back(rtv);
    }
    log_info("varjo", "calibration targets drawn in the headset: " + std::to_string(n) + " views, " +
                          std::to_string(width) + " x " + std::to_string(height) + " px");
    return true;
  }

  // The target's picture, `disc` px in radius with a dot `dot` px: anti-aliased, on black.
  ID3D11Texture2D* disc_texture(int disc, int dot) {
    auto& t = discs[{disc, dot}];
    if (t) return t.Get();
    const int size = 2 * disc + 3;
    const double c = (size - 1) / 2.0;
    std::vector<std::uint8_t> px(static_cast<std::size_t>(size) * size * 4);
    for (int y = 0; y < size; ++y) {
      for (int x = 0; x < size; ++x) {
        const double r = std::hypot(x - c, y - c);
        const double outer = std::clamp(disc + 0.5 - r, 0.0, 1.0);
        const double inner = std::clamp(dot + 0.5 - r, 0.0, 1.0);
        std::uint8_t* p = &px[(static_cast<std::size_t>(y) * size + x) * 4];
        p[0] = p[1] = p[2] = srgb(outer - inner);
        p[3] = 255;
      }
    }
    D3D11_TEXTURE2D_DESC d{};
    d.Width = d.Height = static_cast<UINT>(size);
    d.MipLevels = d.ArraySize = 1;
    d.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_DEFAULT;
    D3D11_SUBRESOURCE_DATA data{px.data(), static_cast<UINT>(size * 4), 0};
    if (FAILED(device->CreateTexture2D(&d, &data, &t))) return nullptr;
    return t.Get();
  }

  // The target in view `i` of image `image`: projected through that eye, copied there, cut to the view.
  void draw(int image, std::size_t i, const double* eye_from_head, const double* projection, const ShownTarget& s) {
    const auto& vp = views[i].viewport;
    double m[16];
    multiply(projection, eye_from_head, m);
    auto pixel = [&](double h, double v, double& px, double& py) {
      const V4 c = apply(m, head_point(h, v, s.distance_mm));
      if (!(c.w > 1e-9)) return false;  // behind the eye
      px = vp.x + (c.x / c.w + 1) * 0.5 * vp.width;
      py = vp.y + (1 - c.y / c.w) * 0.5 * vp.height;
      return true;
    };
    double x = 0, y = 0, x2 = 0, y2 = 0;
    if (!pixel(s.h_deg, s.v_deg, x, y) || !pixel(s.h_deg + kDiscDeg, s.v_deg, x2, y2)) return;
    const double r = std::hypot(x2 - x, y2 - y);
    const int disc = std::max(2, static_cast<int>(std::lround(r)));
    const int dot = std::max(1, static_cast<int>(std::lround(r * kDotDeg / kDiscDeg)));
    ID3D11Texture2D* t = disc_texture(disc, dot);
    if (t == nullptr) return;
    const int size = 2 * disc + 3;
    const int left = static_cast<int>(std::lround(x)) - size / 2, top = static_cast<int>(std::lround(y)) - size / 2;
    // Cut to the view (a target near its edge shows partly; one beyond it, not at all).
    const int x0 = std::max(left, vp.x), y0 = std::max(top, vp.y);
    const int x1 = std::min(left + size, vp.x + vp.width), y1 = std::min(top + size, vp.y + vp.height);
    if (x1 <= x0 || y1 <= y0) return;
    const D3D11_BOX box{static_cast<UINT>(x0 - left), static_cast<UINT>(y0 - top), 0, static_cast<UINT>(x1 - left),
                        static_cast<UINT>(y1 - top), 1};
    context->CopySubresourceRegion(images[static_cast<std::size_t>(image)].Get(), 0, static_cast<UINT>(x0),
                                   static_cast<UINT>(y0), 0, t, 0, &box);
  }

  void loop();
  void render(const varjo_FrameInfo& info, const double* head, const ShownTarget& s);

  std::mutex control;  // one show() at a time
};

// While targets are up: a session of its own above the applications, Varjo's frame loop, the target
// drawn on each frame; then everything closed, the session last, so the headset shows the
// application again.
void TargetDisplay::Impl::loop() {
  session = varjo_SessionInit();
  if (session == nullptr) {
    failed("no session with Varjo Base");
    return;
  }
  varjo_SessionSetPriority(session, kPriority);
  told = false;
  varjo_FrameInfo* info = varjo_CreateFrameInfo(session);
  if (create()) {
    while (run.load()) {
      varjo_WaitSync(session, info);
      const varjo_Matrix head = varjo_FrameGetPose(session, varjo_PoseType_Center);
      ShownTarget s;
      std::uint64_t number = 0;
      {
        std::lock_guard lock(mutex);
        s = target;
        number = asked;
      }
      render(*info, head.value, s);
      drawn = number;  // submitted: on the headset from the next refresh
    }
  }
  discs.clear();
  clears.clear();
  images.clear();
  descriptions.clear();
  views.clear();
  width = height = 0;
  if (swapchain != nullptr) varjo_FreeSwapChain(swapchain);
  swapchain = nullptr;
  context.Reset();
  device.Reset();
  varjo_FreeFrameInfo(info);
  varjo_SessionShutDown(session);
  session = nullptr;
}

// One frame: the black field, and the target in each view whose eye sees it.
void TargetDisplay::Impl::render(const varjo_FrameInfo& info, const double* head, const ShownTarget& s) {
  varjo_BeginFrameWithLayers(session);
  int32_t image = 0;
  varjo_AcquireSwapChainImage(swapchain, &image);
  const float level = background.load();  // the calibration's background (CalibrationBackground), black by default
  const float field[4] = {level, level, level, 1};
  context->ClearRenderTargetView(clears[static_cast<std::size_t>(image)].Get(), field);
  for (std::size_t i = 0; i < views.size(); ++i) {
    // Fixed to the head: each view's matrix is that eye from the head (its world-to-eye matrix
    // times the head's pose, both of this frame), the projection as Varjo gives it.
    double eye_from_head[16];
    multiply(info.views[i].viewMatrix, head, eye_from_head);
    std::copy(std::begin(eye_from_head), std::end(eye_from_head), views[i].view.value);
    std::copy(std::begin(info.views[i].projectionMatrix), std::end(info.views[i].projectionMatrix),
              views[i].projection.value);
    if (s.visible && sees(descriptions[i].eye, s.eyes)) {
      draw(image, i, eye_from_head, info.views[i].projectionMatrix, s);
    }
  }
  context->Flush();
  varjo_ReleaseSwapChainImage(swapchain);
  layer.header.type = varjo_LayerMultiProjType;
  layer.header.flags = 0;  // opaque: the black field hides the application
  layer.space = varjo_SpaceView;
  layer.viewCount = static_cast<int32_t>(views.size());
  layer.views = views.data();
  varjo_LayerHeader* layers[1] = {&layer.header};
  varjo_SubmitInfoLayers submit{};
  submit.frameNumber = info.frameNumber;
  submit.layerCount = 1;
  submit.layers = layers;
  varjo_EndFrameWithLayers(session, &submit);
  const varjo_Error e = varjo_GetError(session);
  if (e != varjo_NoError && !told) {  // once: this runs 75 times a second
    told = true;
    const char* desc = varjo_GetErrorDesc(e);
    log_warning("varjo", std::string("drawing the calibration target: ") + (desc != nullptr ? desc : "error"));
  }
}

TargetDisplay::TargetDisplay() : impl_(std::make_unique<Impl>()) {}

TargetDisplay::~TargetDisplay() {
  std::lock_guard control(impl_->control);
  impl_->run = false;
  if (impl_->thread.joinable()) impl_->thread.join();
}

void TargetDisplay::show(const ShownTarget& target) {
  Impl& d = *impl_;
  std::lock_guard control(d.control);
  {
    std::lock_guard lock(d.mutex);
    d.target = target;
    ++d.asked;
  }
  if (!target.visible) {
    d.run = false;  // it closes after its current frame; nothing here waits for it
    return;
  }
  if (d.run.load()) return;  // open: the new target from its next frame
  if (d.thread.joinable()) d.thread.join();  // the last one, if it's still closing
  d.broken = false;
  d.run = true;
  d.thread = std::thread([&d] { d.loop(); });
}

void TargetDisplay::set_background(double level) { impl_->background = static_cast<float>(std::clamp(level, 0.0, 1.0)); }

bool TargetDisplay::shown() const {
  const Impl& d = *impl_;
  std::lock_guard lock(d.mutex);
  // Hidden, or it can't draw: nothing to wait for.
  return !d.target.visible || d.broken.load() || d.drawn.load() == d.asked;
}

}  // namespace oi::varjo
