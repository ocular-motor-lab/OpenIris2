// The omlab plugin (docs/spec/OMLAB-SPEC.md, PLUGINS-SPEC 17): OMLab Mobile's recordings, read and
// played in place of the cameras (SPEC 16.8), with what the app measured given with each frame.
#include "omlab.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(omlab, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  // The plugin's only source: a file reader, and the source it opens, "omlab.cameras" (PLUGINS-SPEC 25.2).
  oi::FileReaderRegistry::instance().add({"cameras", "", "OMLab Mobile recording",
                                          [](const std::filesystem::path& p) { return oi::omlab::is_recording(p); },
                                          [](const std::filesystem::path& p) { return oi::omlab::read_session(p); },
                                          [](const std::filesystem::path& p, bool loop, bool recorded_timing) {
                                            return oi::omlab::make_source(p, loop, recorded_timing);
                                          }});
}
