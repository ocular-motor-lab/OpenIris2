#include <catch2/catch_test_macros.hpp>

#include <stdexcept>

#include <nlohmann/json.hpp>

#include "openiris/settings.hpp"

using namespace oi;

TEST_CASE("settings validate type and range") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "px", "x");
  s.declare_int("a.n", 3, 1, 5, "", "n");
  s.declare_choice("a.mode", "fast", {"fast", "slow"}, "mode");
  s.declare_text("a.name", "abc", "name");

  REQUIRE(s.set("a.x", 5.0).empty());
  REQUIRE_FALSE(s.set("a.x", 11.0).empty());
  REQUIRE(s.set("a.x", std::int64_t{2}).empty());  // ints accepted for doubles
  REQUIRE(s.set("a.n", 4.0).empty());              // whole doubles accepted for ints
  REQUIRE_FALSE(s.set("a.n", 4.5).empty());
  REQUIRE_FALSE(s.set("a.mode", std::string("medium")).empty());
  REQUIRE(s.set("a.name", std::string("anything")).empty());
  REQUIRE_FALSE(s.set("a.unknown", 1.0).empty());

  auto snap = s.snapshot();
  REQUIRE(snap->get(s.param<double>("a.x")) == 2.0);
  REQUIRE(snap->get(s.param<int>("a.n")) == 4);
}

TEST_CASE("snapshots are immutable and versioned") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  auto before = s.snapshot();
  s.set("a.x", 3.0);
  auto after = s.snapshot();
  REQUIRE(before->get(s.param<double>("a.x")) == 1.0);
  REQUIRE(after->get(s.param<double>("a.x")) == 3.0);
  REQUIRE(after->version() > before->version());
}

TEST_CASE("static settings change only when the gate allows it") {
  Settings s;
  s.declare_double("a.rate", 100, 1, 1000, "Hz", "", /*dynamic=*/false);
  bool tracking = true;
  s.set_static_gate([&] { return !tracking; });
  REQUIRE_FALSE(s.set("a.rate", 200.0).empty());
  tracking = false;
  REQUIRE(s.set("a.rate", 200.0).empty());
}

TEST_CASE("interactive edits log the start and final value, not every step") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set_logging(true);
  s.begin_edit("a.x");
  for (double v = 1.0; v <= 5.0; v += 0.5) s.set("a.x", v, ChangeOrigin::Ui);
  s.end_edit("a.x");
  REQUIRE(log.size() == 2);
  REQUIRE(log[0] == "edit started a.x");
  REQUIRE(log[1] == "edit finished a.x = 5");
}

TEST_CASE("remote changes are always logged") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set("a.x", 2.0, ChangeOrigin::Remote);
  REQUIRE(log.size() == 1);
}

TEST_CASE("settings round-trip through JSON") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  s.declare_bool("a.on", false, "");
  s.set("a.x", 7.0);
  s.set("a.on", true);
  auto j = s.to_json();
  Settings t;
  t.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  t.declare_bool("a.on", false, "");
  auto problems = t.load_json(j, ChangeOrigin::Profile);
  REQUIRE(problems.empty());
  REQUIRE(t.to_json() == j);
}

TEST_CASE("previews: primitives, shorthands, siblings made full paths, as JSON") {
  using Size = Preview::Size;
  Settings s;
  ParamDesc d;
  d.path = "p.softness";
  d.type = ParamType::Double;
  d.default_value = 8.0;
  d.min = 0;
  d.max = 50;
  d.preview = "edge-band";  // a shorthand: the band of this value around the sibling threshold
  const auto soft = s.declare_per_eye(d);
  const Preview band = s.descriptors()[static_cast<std::size_t>(soft[1])].preview;
  REQUIRE(band.kind == Preview::Kind::Tint);
  REQUIRE(band.test == Preview::Test::Band);
  REQUIRE(band.level == "p.threshold");  // a full path, by its base (both eyes)
  REQUIRE(band.width.empty());           // this setting
  REQUIRE(band == Preview::tint_band("threshold").resolved("p.softness"));
  REQUIRE(to_json(band) == nlohmann::json{{"tint", "band"}, {"level", "p.threshold"}, {"color", "#34D3EB96"}});

  ParamDesc r;
  r.path = "p.max_radius";
  r.type = ParamType::Double;
  r.default_value = 80.0;
  r.preview = Preview::range({"min_area", Size::Area}, {{}, Size::Radius}, "oi/pupil/center");
  const int max_radius = s.declare(r);
  const Preview range = s.descriptors()[static_cast<std::size_t>(max_radius)].preview;
  REQUIRE(range.kind == Preview::Kind::Range);
  REQUIRE(range.min == Preview::Circle{"p.min_area", Size::Area});
  REQUIRE(range.max == Preview::Circle{"", Size::Radius});
  REQUIRE(range == Preview("size-radius").resolved("p.max_radius"));
  REQUIRE(to_json(range) == nlohmann::json{{"range", {{"min", {{"setting", "p.min_area"}, {"size", "area"}}}, {"max", {{"size", "radius"}}}}},
                                           {"center", "oi/pupil/center"},
                                           {"color", "#4C8DFFFF"}});

  // Full paths stay as they are; every shorthand is a primitive.
  REQUIRE(Preview::tint_below("a.b").resolved("p.x").level == "a.b");
  REQUIRE(Preview("threshold-below") == Preview::tint_below());
  REQUIRE(Preview("threshold-above") == Preview::tint_above());
  REQUIRE(Preview("size-area") == Preview::range({{}, Size::Area}, {"max_radius", Size::Radius}, "oi/pupil/center"));
  REQUIRE(Preview("iris-diameter") == Preview::circle_of(Size::Diameter, "oi/pupil/center"));
  REQUIRE(Preview("").empty());
  REQUIRE(to_json(Preview()).is_null());
  REQUIRE_THROWS_AS(Preview("no-such-preview"), std::invalid_argument);
}

TEST_CASE("per-eye settings: two values, the base path sets both") {
  Settings s;
  ParamDesc d;
  d.path = "p.threshold";
  d.type = ParamType::Double;
  d.default_value = 60.0;
  d.min = 0;
  d.max = 255;
  d.role = ParamRole::Subject;
  d.preview = "threshold-below";
  const auto h = s.declare_per_eye_param<double>(d);
  REQUIRE(s.index_of("p.threshold") == -1);
  REQUIRE(s.index_of("p.threshold.left") == h.index[0]);
  REQUIRE(s.index_of("p.threshold.right") == h.index[1]);
  const auto descs = s.descriptors();
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].base == "p.threshold");
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].eye == 1);
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].role == ParamRole::Subject);

  REQUIRE(s.set("p.threshold.right", 70.0).empty());
  REQUIRE(s.snapshot()->get(h[0]) == 60.0);
  REQUIRE(s.snapshot()->get(h[1]) == 70.0);
  REQUIRE(s.set("p.threshold", 40.0).empty());  // both eyes
  REQUIRE(s.snapshot()->get(h[0]) == 40.0);
  REQUIRE(s.snapshot()->get(h[1]) == 40.0);
  REQUIRE_FALSE(s.set("p.threshold", 400.0).empty());  // still validated
  REQUIRE_FALSE(s.set("p.nothing", 1.0).empty());
  // Profiles and JSON: both forms load.
  REQUIRE(s.load_json(nlohmann::json{{"p.threshold", 30}, {"p.threshold.left", 20}}, ChangeOrigin::Profile).empty());
  REQUIRE(s.to_json()["p.threshold.right"] == 30.0);
}
