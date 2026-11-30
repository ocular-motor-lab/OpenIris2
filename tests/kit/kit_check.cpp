// The plugin kit's check (PLUGINS-SPEC 22.2), run by run.cmake: the example plugin, built outside
// OpenIris 2's build with its kit, loads as an added plugin; registers its step, its output and its
// profile; and runs in the tracker. Exits 0 if so, and otherwise says what failed.
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <random>
#include <string>
#include <thread>

#include "kit_example/outputs.hpp"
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
  // Only its own module, every plugin on, and preferences of its own: as OpenIris 2's tests.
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
  const oi::OutputDef* value = oi::OutputCatalog::instance().find("kit_example/value");
  KIT_CHECK(value != nullptr);
  KIT_CHECK(oi::OutputCatalog::instance().source_of(*value) == "kit_example");

  bool ran = false;
  {
    oi::Tracker t;
    bool listed = false;
    for (const auto& p : t.profiles()) listed = listed || (p.name == "Kit example" && p.built_in);
    KIT_CHECK(listed);
    KIT_CHECK(t.load_profile("Kit example").empty());
    t.commands().invoke("tracking.start");
    for (int i = 0; i < 100 && !ran; ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
      if (const auto sample = t.latest_sample()) {
        const auto v = sample->read<oi::out::kit_example::Value>(oi::Eye::Left);
        ran = v.good() && v->value == 42;
      }
    }
    t.commands().invoke("tracking.stop");
  }
  std::error_code ec;
  fs::remove_all(preferences, ec);
  KIT_CHECK(ran);
  std::cout << "kit check: the example plugin, built with the kit, loaded and ran\n";
  return 0;
}
