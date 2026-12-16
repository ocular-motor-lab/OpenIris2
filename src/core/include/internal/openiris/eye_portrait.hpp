// A kind of eye, drawn (PLUGINS-SPEC 8.5.4, UI-SPEC Settings, Eye model): both eyes of an eye population seen from the front by one camera on the
// midline, one light just below it, both eyes looking at infinity (parallel lines of sight), by the same ray tracer as the rendered eyes
// (RENDERED-EYE-SPEC). The picture is a function of the population alone: its globe, cornea, limbus and pupil, its alpha and vertical-to-horizontal ratio, its eyes' distance
// and the middle of its pupil's range; everything else the renderer draws is Le Grand's, scaled with the eye (the lids, the lashes, the face).
#pragma once

#include "openiris/eye_population.hpp"
#include "openiris/video_source.hpp"

namespace oi {

/// The portrait of `population`, `width` pixels wide: the picture covers the eyes' distance plus 3.2 globe radii (each eye and the skin beside it), 0.42 as high.
/// The camera and the light are placed in units of the eyes' distance, so every kind of eye is seen from the same angles: the camera 6 eye distances in
/// front of the point between the eyes, the light 0.6 below it (5.7° off the camera's axis, as the five-camera bar's: the pupil stays dark, and the
/// cornea's reflection of the light, P1, shows just under it). The lines of sight are straight ahead, so an eye whose optical axis is far from its line of sight
/// (a mouse's, alpha tens of degrees) is seen from the side of its cornea.
[[nodiscard]] GrayImage render_eye_portrait(const EyePopulation& population, int width = 640);

}  // namespace oi
