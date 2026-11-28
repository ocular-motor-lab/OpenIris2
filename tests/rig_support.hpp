// For tests that need the rig a simulated source draws with. The rig is the profile's (PLUGINS-SPEC 8.15): nothing copies a source's
// geometry into it, so a test that wants the cameras and lights of the synthetic or the rendered eyes gives them here, once, by hand,
// from the presets the tools draw with (`synthetic_camera_rig`, `rendered_camera_rig`, `rendered_rig_shared`).
#pragma once

#include <string>

#include "openiris/eye_population.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/rig.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/synthetic.hpp"
#include "openiris/tracker.hpp"

namespace oi::test {

/// Gives the tracker's rig what `source` draws with: each camera's place and lens and what it sees, the lights, and the kind of eye
/// drawn. The cameras are the tracker's own: `source` has as many (the rig's count is not changed). A source that is neither the synthetic
/// nor the rendered eyes gives the declared default camera.
inline void use_rig_of(Tracker& t, const FrameSource& source) {
  Settings& s = t.settings();
  const auto cameras = source.cameras();
  const int n = static_cast<int>(cameras.size());
  const auto* rendered = dynamic_cast<const RenderedEyeSource*>(&source);
  const bool synthetic = dynamic_cast<const SyntheticEyeSource*>(&source) != nullptr;
  for (int c = 0; c < n; ++c) {
    const std::size_t i = static_cast<std::size_t>(c);
    CameraRig rig = default_camera_rig(source.eye_seen_by(c));
    if (rendered) {
      rig = rendered_camera_rig(rendered->params(), c);
    } else if (synthetic) {
      rig = synthetic_camera_rig(source.eye_seen_by(c), cameras[i].width, cameras[i].height);
    }
    set_camera_rig(s, c, rig, ChangeOrigin::Code);
    s.set(camera_sees_path(c), camera_view_of(source, c), ChangeOrigin::Code);
  }
  (void)set_rig_shared(s, rendered ? rendered_rig_shared(rendered->params()) : RigShared{}, ChangeOrigin::Code);
  if (synthetic) s.set(kSubjectPopulation, "le-grand", ChangeOrigin::Code);  // the typical eye the synthetic eyes draw
}

/// The same for the source the tracker has now.
inline void use_rig_of_source(Tracker& t) { use_rig_of(t, *t.source()); }

}  // namespace oi::test
