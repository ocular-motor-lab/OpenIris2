// The eyelink plugin (plugins/eyelink/README.md, PLUGINS-SPEC 17): EyeLink eye images saved as a
// folder of JPEGs, read and played in place of the cameras (SPEC 16.8). Two file readers, one for each
// device: `eyelink.cameras.eyelink3` and `eyelink.cameras.glasses`, which are also the IDs of the sources
// they open.
#include "eyelink.hpp"
#include "openiris/plugin.hpp"

OI_PLUGIN(eyelink, OI_CORE_VERSION, OI_PLUGIN_DESCRIPTION) {
  for (const oi::eyelink::Device device : {oi::eyelink::Device::EyeLink3, oi::eyelink::Device::Glasses}) {
    const oi::eyelink::DeviceInfo& info = oi::eyelink::device_info(device);
    oi::FileReaderRegistry::instance().add(
        {"cameras", info.method, info.title,
         [device](const std::filesystem::path& p) { return oi::eyelink::is_recording(device, p); },
         [device](const std::filesystem::path& p) { return oi::eyelink::read_session(device, p); },
         [device](const std::filesystem::path& p, bool loop, bool recorded_timing) {
           return oi::eyelink::make_source(device, p, loop, recorded_timing);
         },
         {}});  // the ID is composed by the registry
  }
}
