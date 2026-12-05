// The Purkinje images of an eye model (docs/spec/P4-SPEC.md 9, PLUGINS-SPEC 8.5.3): where the reflection of a light off the eye's surface k shows in the eye's
// camera, traced through the eye's surfaces (`eye_trace`, the code the renderer draws with). The eye model's fit and its gaze solve run this; so does anything
// that predicts a Purkinje image of an eye: a light at its place, a camera at its place, the eye wherever its gaze and its head put it, so a head's move shows in
// the image as the optics make it, with nothing fitted for it.
#pragma once

#include "openiris/eye_model.hpp"
#include "openiris/eye_surfaces.hpp"
#include "openiris/eye_trace.hpp"

namespace oi {

/// Where Purkinje image `k` (0 = P1, the cornea's front, to 3 = P4, the lens's back) of the light at `light` (the eye's frame, mm) shows (`x`, `y`, px) in
/// `eye`'s camera when the pupil's axis is `axis` (the surfaces' optic axis, from the globe's center at that gaze, `eye_center_at`): the pixel whose ray, refracted
/// and reflected as the surfaces' laws say, leaves the eye straight at the light. `surfaces` are the eye's (`EyeSurfaces::from_eye`). False when the camera sees no
/// such image (the reflection is off the cornea's cap, behind the iris, or not there) or the lens isn't known. `search`: when the first try (from where a plain
/// mirror would put it) doesn't settle, a search over the pupil's image; off for a fit or a solve, whose steps are small and which can step back.
[[nodiscard]] bool eye_purkinje(const Eye3D& eye, const EyeSurfaces& surfaces, const Vec3& axis, const Vec3& light, int k, double& x, double& y, bool search = false);

}  // namespace oi
