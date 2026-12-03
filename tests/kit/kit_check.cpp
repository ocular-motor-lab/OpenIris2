// The SDK's check (PLUGINS-SPEC 22.2), run by run.cmake: the example plugin, built outside OpenIris 2's
// build against the installed SDK, loads as an added plugin; registers its steps, outputs and
// profile; and runs in the tracker, its network included. Exits 0 if so, and otherwise says what failed.
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <thread>

#include "kit_example/outputs.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/tracker.hpp"

#define KIT_CHECK(condition)                                                                       \
  do {                                                                                             \
    if (!(condition)) {                                                                            \
      std::cerr << "kit check failed, line " << __LINE__ << ": " #condition << '\n';             \
      return 1;                                                                                    \
    }                                                                                              \
  } while (false)

namespace {

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

}  // namespace

int main() {
  namespace fs = std::filesystem;
  // Only its own module (its models are in its folder), every plugin on, and preferences of its own: as OpenIris 2's tests.
  const fs::path preferences =
      fs::temp_directory_path() / ("openiris2-kit-check-" + std::to_string(std::random_device{}()));
  fs::create_directories(preferences);
  set_env("OPENIRIS_PREFERENCES", preferences.string());
  set_env("OPENIRIS_PLUGINS", KIT_PLUGINS_DIR);
  set_env("OPENIRIS_NO_USER_PLUGINS", "1");
  oi::set_plugins_all_on();
  oi::load_plugins();

  bool loaded = false;
  for (const auto& m : oi::plugin_modules()) {
    if (m.name != "kit_example") continue;
    std::cout << "kit_example " << m.version << ": " << m.status << ' ' << m.reason << '\n';
    loaded = m.status == "loaded" && !m.shipped;
  }
  KIT_CHECK(loaded);
  KIT_CHECK(oi::StageRegistry::instance().plugin_of("kit_example.value.constant") == "kit_example");
  KIT_CHECK(oi::StageRegistry::instance().plugin_of("kit_example.value.model") == "kit_example");
  for (const char* id : {"kit_example/value", "kit_example/value/doubled"}) {
    const oi::OutputDef* def = oi::OutputCatalog::instance().find(id);
    KIT_CHECK(def != nullptr);
    KIT_CHECK(oi::OutputCatalog::instance().source_of(*def) == "kit_example");
  }

  bool ran = false;
  {
    oi::Tracker t;
    bool listed = false;
    for (const auto& p : t.profiles()) listed = listed || (p.name == "Kit example" && p.built_in);
    KIT_CHECK(listed);
    KIT_CHECK(t.load_profile("Kit example").empty());
    // The step's setting is at its address, with its default; changed, the step writes what it says.
    const std::string setting = "pipeline.kit_example.value.constant.value";
    KIT_CHECK(t.commands().invoke("settings.get", {{"path", setting}}) == 42.0);
    t.commands().invoke("settings.set", {{"path", setting}, {"value", 7.0}});
    t.commands().invoke("tracking.start");
    for (int i = 0; i < 200 && !ran; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      if (const auto sample = t.latest_sample()) {
        const auto value = sample->read<oi::out::kit_example::Value>(oi::Eye::Left);
        const auto doubled = sample->read<oi::out::kit_example::ValueDoubled>(oi::Eye::Left);
        const auto center = sample->read<oi::out::PupilCenter>(oi::Eye::Left);
        // The network doubles the pupil's x, as float32.
        ran = value.good() && value->value == 7.0 && doubled.good() && center.good() &&
              std::abs(doubled->value - 2.0 * center->center.x) < 1e-3;
      }
    }
    t.commands().invoke("tracking.stop");
  }
  std::error_code ec;
  fs::remove_all(preferences, ec);
  KIT_CHECK(ran);
  std::cout << "kit check: the example plugin, built against the installed SDK, loaded and ran\n";
  return 0;
}
