// The omlab plugin (docs/spec/OMLAB-SPEC.md, PLUGINS-SPEC 17): OMLab Mobile's recordings, read and
// played in place of the cameras (SPEC 16.8), with what the app measured given with each frame.
#include "omlab.hpp"
#include "openiris/plugin.hpp"

namespace {

/// The phone's front camera, one camera that sees the face (the face stage finds the eyes, as with a webcam): the rig's default for it,
/// not calibrated. What the source gave before templates was the phone's model as a key and these defaults; a phone's own geometry
/// by its model is not known yet.
oi::RigTemplate omlab_template() {
  oi::RigTemplate t;
  t.name = "Phone front camera";
  t.description = "One camera facing the subject, the rig's default: a phone model's own placement is not known";
  t.cameras = {oi::default_camera_rig(-1)};
  t.sees = {"face"};
  return t;
}

}  // namespace

OI_PLUGIN(omlab, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  oi::FileReaderRegistry::instance().add({"omlab", "OMLab Mobile recording",
                                          [](const std::filesystem::path& p) { return oi::omlab::is_recording(p); },
                                          [](const std::filesystem::path& p) { return oi::omlab::read_session(p); },
                                          [](const std::filesystem::path& p, bool loop, bool recorded_timing) {
                                            return oi::omlab::make_source(p, loop, recorded_timing);
                                          },
                                          {omlab_template()}});
}
