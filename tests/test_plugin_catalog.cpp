// The plugin catalog (PLUGINS-SPEC 2, 10): every plugin describes itself, and the outputs it names
// exist in docs/outputs/.
#include <catch2/catch_test_macros.hpp>

#include <filesystem>

#include "openiris/plugin_catalog.hpp"
#include "openiris/tracker.hpp"

using namespace oi;
namespace fs = std::filesystem;

TEST_CASE("every plugin in the build describes what it reads and produces") {
  Tracker t;  // registers the built-in plugins
  const auto all = describe_plugins();
  REQUIRE(all.size() >= 5);
  for (const auto& p : all) {
    INFO(p["id"].get<std::string>());
    REQUIRE_FALSE(p["user"].get<std::string>().empty());
    REQUIRE_FALSE(p["developer"].get<std::string>().empty());
    REQUIRE_FALSE(p["inputs"].empty());
    REQUIRE_FALSE(p["outputs"].empty());
  }
}

TEST_CASE("the core outputs plugins name are defined in docs/outputs/") {
  Tracker t;
  const fs::path outputs = fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "outputs";
  for (const auto& p : describe_plugins()) {
    for (const char* side : {"inputs", "outputs"}) {
      for (const auto& port : p[side]) {
        const std::string id = port["id"];
        if (id.rfind("oi/", 0) != 0) continue;  // images, frames, events, views
        INFO(p["id"].get<std::string>() << " " << side << " " << id);
        REQUIRE(fs::exists(outputs / (id + ".json")));
      }
    }
  }
}

TEST_CASE("plugins list their settings, per-eye ones once") {
  Tracker t;
  const auto pupil = describe_plugins("pupil.centroid");
  REQUIRE(pupil.size() == 1);
  REQUIRE(pupil[0]["kind"] == "eye_stage");
  REQUIRE(pupil[0]["slot"] == "pupil");
  int thresholds = 0;
  for (const auto& s : pupil[0]["settings"]) {
    if (s["path"] == "pipeline.pupil.threshold") {
      ++thresholds;
      REQUIRE(s["per_eye"] == true);
      REQUIRE(s["role"] == "subject");
      REQUIRE(s["units"] == "gray level");
    }
  }
  REQUIRE(thresholds == 1);
  REQUIRE(describe_plugins("no.such.plugin").empty());
}

TEST_CASE("plugins.describe works as a command") {
  Tracker t;
  const auto all = t.commands().invoke("plugins.describe");
  REQUIRE(all["plugins"].size() == describe_plugins().size());
  const auto one = t.commands().invoke("plugins.describe", {{"id", "saccades.velocity"}});
  REQUIRE(one["plugins"].size() == 1);
  REQUIRE(one["plugins"][0]["causal"] == true);
}
