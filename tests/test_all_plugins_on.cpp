// Every test runs with every plugin on, whatever this computer's plugins.json says (PLUGINS-SPEC
// 21.8): before any test loads the plugins, so a result never depends on what someone turned off.
// In the environment too, for the programs a test starts (openiris2-serve).
#include <cstdlib>

#include "openiris/plugin_loader.hpp"

namespace {
const bool kAllOn = [] {
  // Except in the program a test starts to read a plugins.json (test_plugins_on.cpp).
  if (std::getenv("OPENIRIS_TEST_PLUGINS_FROM_FILE") != nullptr) return false;
#if defined(_WIN32)
  _putenv_s("OPENIRIS_PLUGINS_ALL_ON", "1");
#else
  setenv("OPENIRIS_PLUGINS_ALL_ON", "1", 1);
#endif
  oi::set_plugins_all_on();
  return true;
}();
}  // namespace
