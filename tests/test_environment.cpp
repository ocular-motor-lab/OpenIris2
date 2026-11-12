// What every test runs in, set before any test starts:
// - every plugin on, whatever this computer's plugins.json says (PLUGINS-SPEC 21.8), so a result
//   never depends on what someone turned off; in the environment too, for the programs a test
//   starts (openiris2-serve);
// - no plugins from the user's plugins folder (PLUGINS-SPEC 22.3), so what this computer has
//   installed doesn't change a result either;
// - a preferences folder of the test program's own, removed when it ends: the tests never read or
//   write this computer's choices (plugins.json, the cameras' rigs.json, the app's preferences).
#include <cstdlib>
#include <filesystem>
#include <random>
#include <string>

#include "openiris/plugin_loader.hpp"

namespace {

void set_env(const char* name, const std::string& value) {
#if defined(_WIN32)
  _putenv_s(name, value.c_str());
#else
  setenv(name, value.c_str(), 1);
#endif
}

struct TestEnvironment {
  std::filesystem::path preferences;
  TestEnvironment() {
    // The program a test starts to read a plugins.json (test_plugins_on.cpp) is given its own.
    if (std::getenv("OPENIRIS_TEST_PLUGINS_FROM_FILE") != nullptr) return;
    std::mt19937_64 rng(std::random_device{}());
    preferences = std::filesystem::temp_directory_path() / ("openiris2-test-preferences-" + std::to_string(rng()));
    std::error_code ec;
    std::filesystem::create_directories(preferences, ec);
    set_env("OPENIRIS_PREFERENCES", preferences.string());
    set_env("OPENIRIS_PLUGINS_ALL_ON", "1");
    oi::set_plugins_all_on();
    // Nor the plugins installed on this computer (PLUGINS-SPEC 22.3).
    set_env("OPENIRIS_NO_USER_PLUGINS", "1");
  }
  ~TestEnvironment() {
    std::error_code ec;
    if (!preferences.empty()) std::filesystem::remove_all(preferences, ec);
  }
};

const TestEnvironment kEnvironment;

}  // namespace
