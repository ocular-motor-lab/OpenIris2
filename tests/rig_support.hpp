// For tests that need the rig a simulated source draws with. The rig is the profile's (PLUGINS-SPEC 8.15): nothing copies a source's
// geometry into it, so a test that wants the cameras and lights of the synthetic or the rendered eyes gives them here, once, by hand.
// This is the one place that reads what a source type knows of its geometry (its offers); step 3 of 8.15 replaces it.
#pragma once

#include <string>

#include "openiris/eye_population.hpp"
#include "openiris/rig.hpp"
#include "openiris/settings.hpp"
#include "openiris/source.hpp"
#include "openiris/tracker.hpp"

namespace oi::test {

/// Gives the tracker's rig what `source` draws with: each camera's place and lens and what it sees, the lights, and the kind of eye
/// drawn. The cameras are the tracker's own: `source` has as many (the rig's count is not changed).
inline void use_rig_of(Tracker& t, const FrameSource& source) {
  Settings& s = t.settings();
  const int n = static_cast<int>(source.cameras().size());
  for (int c = 0; c < n; ++c) {
    set_camera_rig(s, c, source.camera_rig(c).value_or(default_camera_rig(source.eye_seen_by(c))), ChangeOrigin::Code);
    s.set(camera_sees_path(c), camera_view_of(source, c), ChangeOrigin::Code);
  }
  (void)set_rig_shared(s, source.rig_shared().value_or(RigShared{}), ChangeOrigin::Code);
  if (const std::string population = source.eye_population(); !population.empty()) s.set(kSubjectPopulation, population, ChangeOrigin::Code);
}

/// The same for the source the tracker has now.
inline void use_rig_of_source(Tracker& t) { use_rig_of(t, *t.source()); }

}  // namespace oi::test
