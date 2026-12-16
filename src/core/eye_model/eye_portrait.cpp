#include "openiris/eye_portrait.hpp"

#include <algorithm>
#include <cmath>

#include "openiris/eye_surfaces.hpp"
#include "openiris/frame.hpp"
#include "openiris/rendered_eye.hpp"

namespace oi {

namespace {
// The framing, in units of the eyes' distance and of the globe's radius, so a mouse's eyes and a human's are seen the same way.
constexpr double kCameraDistance = 6.0;  // eye distances from the point between the eyes' centers of rotation
constexpr double kLightBelow = 0.6;      // eye distances below the camera: 5.7° off its axis seen from the eyes
constexpr double kMargin = 3.2;          // the picture is the eyes' distance wide plus this many globe radii: each eye and the skin beside it
constexpr double kHeightShare = 0.42;    // its height over its width
constexpr double kLightRadius = 0.06;    // eye distances: the light's disc
constexpr double kPixelUm = 6.0;
}  // namespace

GrayImage render_eye_portrait(const EyePopulation& population, int width) {
  GrayImage out;
  RenderedEyeParams p;
  p.width = std::clamp(width, 64, 4096);
  p.height = std::max(16, static_cast<int>(std::lround(p.width * kHeightShare)));
  p.setup = RenderedSetup::Custom;
  p.lights = RenderedLights::Custom;
  p.rig = RenderedCameraRig::BothEyes;
  p.noise = 0;
  p.motion = 0;
  p.blinks = 0;
  p.samples = 3;
  // The kind of eye: its globe, its two numbers the renderer takes apart from it, and the middle of its pupil's range.
  p.population = population.name;
  p.geometry = EyeSurfaces::from_population(population);
  p.alpha = population.alpha_h_deg;
  p.vertical_to_horizontal_ratio = population.vertical_to_horizontal_ratio.mean;
  p.ipd = population.mm(population.eye_distance);
  p.pupil_diameter = 0.5 * (population.mm(population.pupil_min) + population.mm(population.pupil_max));
  p.pupil_variation = 0;
  p.led_radius = kLightRadius * p.ipd;

  // One camera on the midline in front of the eyes, looking back at them, its image as a camera facing them has it: the subject's left eye on its right (the
  // rig's frame: x forward, y to the subject's right, z down).
  RenderedCameraParams& cam = p.cameras[0];
  const double distance = kCameraDistance * p.ipd;
  cam.posed = true;
  cam.position = {.x = distance, .y = 0.0, .z = 0.0};
  cam.forward = {.x = -1.0, .y = 0.0, .z = 0.0};
  cam.right = {.x = 0.0, .y = -1.0, .z = 0.0};  // the subject's left
  cam.down = {.x = 0.0, .y = 0.0, .z = 1.0};
  cam.distance = distance;
  cam.pixel_size = kPixelUm;
  // The lens that fits the view's width at the eyes' front (the cornea's apex is in front of the rest center by the apex's distance).
  const double apex = population.mm(population.cornea_offset) + population.mm(population.cornea_radius);
  const double view_width = p.ipd + kMargin * population.globe_radius_mm();
  const double focal_px = p.width * (distance - apex) / view_width;
  cam.focal_length = focal_px * kPixelUm * 1e-3;
  cam.roi = {};
  // The light below the camera, seen from the point between the eyes.
  cam.leds = 1;
  cam.led[0] = {.azimuth = 0.0,
                .elevation = -std::atan2(kLightBelow, kCameraDistance) * kDegPerRad,
                .distance = p.ipd * std::hypot(kCameraDistance, kLightBelow)};

  // Both eyes look at infinity: their lines of sight parallel, straight ahead.
  std::array<RenderedEyeState, kEyeCount> states{};
  for (Eye e : kEyes) states[static_cast<std::size_t>(index(e))] = rendered_eye_looking(e, 0.0, 0.0, 0.0, p);

  FramePool pool(1, p.width, p.height);
  FrameRef ref = pool.acquire();
  if (!ref) return out;
  Frame& frame = *ref.writable();
  frame.resize(p.width, p.height);
  render_rendered_camera(frame, p, 0, states, Rect{0, 0, p.width, p.height}, 1);
  out.width = frame.width();
  out.height = frame.height();
  out.pixels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
  for (int r = 0; r < out.height; ++r) {
    std::copy_n(frame.row(r), out.width, out.pixels.data() + static_cast<std::size_t>(r) * static_cast<std::size_t>(out.width));
  }
  return out;
}

}  // namespace oi
