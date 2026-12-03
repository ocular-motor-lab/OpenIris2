#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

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

TEST_CASE("a setting changes only in the states its live level allows") {
  Settings s;
  s.declare_double("a.rate", 100, 1, 1000, "Hz", "", Live::Idle);
  s.declare_double("a.pose", 0, -10, 10, "mm", "", Live::Tracking);
  s.declare_double("a.gain", 1, 0, 10, "", "");  // Live::Recording: any time
  Live now = Live::Recording;
  s.set_state_gate([&] { return now; });
  // Recording: only what can change while recording.
  CHECK(s.set("a.rate", 200.0) == "a.rate can only change while not tracking");
  CHECK(s.set("a.pose", 2.0) == "a.pose can't change while recording or calibrating");
  CHECK(s.set("a.gain", 2.0).empty());
  // Tracking: also what can change while tracking.
  now = Live::Tracking;
  CHECK_FALSE(s.set("a.rate", 200.0).empty());
  CHECK(s.set("a.pose", 2.0).empty());
  CHECK(s.set("a.gain", 3.0).empty());
  // Idle: everything.
  now = Live::Idle;
  CHECK(s.set("a.rate", 200.0).empty());
  // A group of changes is refused whole when one of them can't.
  now = Live::Recording;
  CHECK_FALSE(s.set(std::vector<std::pair<std::string, Value>>{{"a.gain", 5.0}, {"a.pose", 4.0}}).empty());
  CHECK(s.snapshot()->get(s.param<double>("a.gain")) == 3.0);
}

TEST_CASE("interactive edits log the start and final value, not every step") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.begin_edit("a.x");
  for (double v = 1.0; v <= 5.0; v += 0.5) s.set("a.x", v, ChangeOrigin::Ui);
  s.end_edit("a.x");
  REQUIRE(log.size() == 2);
  REQUIRE(log[0] == "edit started a.x");
  REQUIRE(log[1] == "edit finished a.x = 5");
}

TEST_CASE("a person's edits are always logged; what the program changes itself isn't") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "", "");
  std::vector<std::string> log;
  s.set_event_sink([&](const std::string& m) { log.push_back(m); });
  s.set("a.x", 2.0, ChangeOrigin::Remote);
  s.set("a.x", 3.0, ChangeOrigin::Ui);
  REQUIRE(log.size() == 2);
  CHECK(log[0] == "setting a.x = 2 (remote)");
  CHECK(log[1] == "setting a.x = 3 (ui)");
  s.set("a.x", 4.0, ChangeOrigin::Code);
  s.set("a.x", 5.0, ChangeOrigin::Profile);
  CHECK(log.size() == 2);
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
  d.path = "p.width";
  d.type = ParamType::Double;
  d.default_value = 8.0;
  d.min = 0;
  d.max = 50;
  d.preview = "edge-band";  // a shorthand: the band of this value around the sibling threshold
  const auto width = s.declare_per_eye(d);
  const Preview band = s.descriptors()[static_cast<std::size_t>(width[1])].preview;
  REQUIRE(band.kind == Preview::Kind::Tint);
  REQUIRE(band.test == Preview::Test::Band);
  REQUIRE(band.level == "p.threshold");  // a full path, by its base (both eyes)
  REQUIRE(band.width.empty());           // this setting
  REQUIRE(band == Preview::tint_band("threshold").resolved("p.width"));
  REQUIRE(to_json(band) == nlohmann::json{{"tint", "band"}, {"level", "p.threshold"}, {"color", "#34D3EB96"}});

  ParamDesc r;
  r.path = "p.max_radius";
  r.type = ParamType::Double;
  r.default_value = 80.0;
  r.preview = Preview::range({"min_radius", Size::Radius}, {{}, Size::Radius}, "oi/pupil/center");
  const int max_radius = s.declare(r);
  const Preview range = s.descriptors()[static_cast<std::size_t>(max_radius)].preview;
  REQUIRE(range.kind == Preview::Kind::Range);
  REQUIRE(range.min == Preview::Circle{"p.min_radius", Size::Radius});
  REQUIRE(range.max == Preview::Circle{"", Size::Radius});
  REQUIRE(to_json(range) == nlohmann::json{{"range", {{"min", {{"setting", "p.min_radius"}, {"size", "radius"}}}, {"max", {{"size", "radius"}}}}},
                                           {"center", "oi/pupil/center"},
                                           {"color", "#4C8DFFFF"}});

  // A zoom: a window around a place (else another), the pixels above a number an output gives tinted, on the image smoothed as its step smooths it.
  ParamDesc z;
  z.path = "p.p4_threshold";
  z.type = ParamType::Double;
  z.default_value = 20.0;
  z.preview = Preview::zoom("dpi/p4", "dpi/p4/predicted", "dpi/p4", "level", 0.75)
                  .smoothed_by("p.blur")
                  .leaving_out("oi/pupil/ellipse", "p.margin", "oi/glints", "p.exclusion");
  const int zoomed = s.declare(z);
  const Preview zoom = s.descriptors()[static_cast<std::size_t>(zoomed)].preview;
  REQUIRE(zoom.kind == Preview::Kind::Zoom);
  REQUIRE(zoom.center == "dpi/p4");
  REQUIRE(zoom.fallback == "dpi/p4/predicted");
  REQUIRE(zoom.level_output == "dpi/p4");
  REQUIRE(zoom.level_field == "level");
  REQUIRE(zoom.keep_output == "oi/pupil/ellipse");
  REQUIRE(zoom.keep_shrink == "p.margin");
  REQUIRE(zoom.drop_center == "oi/glints");
  REQUIRE(zoom.drop_radius == "p.exclusion");
  REQUIRE(zoom.window_mm == 0.75);
  REQUIRE(zoom.blur == "p.blur");
  const auto zoom_json = to_json(zoom);
  REQUIRE(zoom_json == nlohmann::json{{"zoom", {{"window_mm", 0.75}, {"fallback", "dpi/p4/predicted"}, {"level", {{"output", "dpi/p4"}, {"field", "level"}}},
                                                  {"keep", {{"output", "oi/pupil/ellipse"}, {"shrink", "p.margin"}}},
                                                  {"drop", {{"center", "oi/glints"}, {"radius", "p.exclusion"}}}}},
                                      {"blur", "p.blur"},
                                      {"center", "dpi/p4"},
                                      {"color", "#FFD60A96"}});
  REQUIRE(preview_from_json(zoom_json) == zoom);  // the same from a remote interface's JSON

  // Full paths stay as they are; every shorthand is a primitive.
  REQUIRE(Preview::tint_below("a.b").resolved("p.x").level == "a.b");
  REQUIRE(Preview("threshold-below") == Preview::tint_below());
  REQUIRE(Preview("threshold-above") == Preview::tint_above());
  REQUIRE_THROWS_AS(Preview("size-min"), std::invalid_argument);  // went with the largest pupil's setting
  REQUIRE(Preview::range({{}, Size::Area}, {"max_radius", Size::Radius}).min.size == Size::Area);  // areas still draw
  REQUIRE_THROWS_AS(Preview("iris-diameter"), std::invalid_argument);  // went with iris.manual (PLUGINS-SPEC 8.13)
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
  d.preview = "threshold-below";
  const auto h = s.declare_per_eye_param<double>(d);
  REQUIRE(s.index_of("p.threshold") == -1);
  REQUIRE(s.index_of("p.threshold.left") == h.index[0]);
  REQUIRE(s.index_of("p.threshold.right") == h.index[1]);
  const auto descs = s.descriptors();
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].base == "p.threshold");
  REQUIRE(descs[static_cast<std::size_t>(h.index[1])].eye == 1);
  REQUIRE_FALSE(descs[static_cast<std::size_t>(h.index[1])].preview.empty());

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

TEST_CASE("settings: listeners hear each change, declarations and resets, and can read the settings") {
  Settings s;
  s.declare_double("a.x", 1.0, 0.0, 10.0, "px", "x");
  std::vector<SettingsChange> heard;
  const int id = s.on_change([&](const SettingsChange& c) {
    // Outside the settings' lock: reading them from a listener doesn't deadlock.
    CHECK(s.snapshot()->version() >= c.version);
    heard.push_back(c);
  });

  REQUIRE(s.set("a.x", 2.0, ChangeOrigin::Ui).empty());
  REQUIRE(heard.size() == 1);
  CHECK_FALSE(heard[0].schema);
  CHECK(heard[0].origin == ChangeOrigin::Ui);
  REQUIRE(heard[0].values.size() == 1);
  CHECK(heard[0].values[0].first == "a.x");
  CHECK(std::get<double>(heard[0].values[0].second) == 2.0);
  CHECK(heard[0].version == s.snapshot()->version());

  REQUIRE(s.set("a.x", 2.0).empty());       // no change: nothing to hear
  REQUIRE_FALSE(s.set("a.x", 99.0).empty());  // refused: nothing either
  CHECK(heard.size() == 1);

  const auto schema = s.snapshot()->schema();
  s.declare_bool("a.on", true, "on");
  REQUIRE(heard.size() == 2);
  CHECK(heard[1].schema);
  CHECK(s.snapshot()->schema() == schema + 1);
  s.declare_bool("a.on", true, "on");  // declared again: nothing new
  CHECK(heard.size() == 2);

  REQUIRE(s.set("a.on", false).empty());
  s.reset_to_defaults();
  REQUIRE(heard.size() == 4);
  CHECK(heard[3].origin == ChangeOrigin::Profile);
  CHECK(heard[3].values.size() == 2);  // a.x and a.on, in one change

  s.remove_change_listener(id);
  REQUIRE(s.set("a.x", 3.0).empty());
  CHECK(heard.size() == 4);
}

TEST_CASE("settings: a folder or a file says so, so an interface can offer its dialog") {
  Settings s;
  s.declare_folder("recording.folder", "/data", "Where.");
  s.declare_file("x.model_file", "", {"onnx"}, "Which network.");
  s.declare_text("recording.participant", "", "Who.");
  const auto descs = s.descriptors();
  auto desc = [&](const std::string& path) {
    for (const auto& d : descs) {
      if (d.path == path) return d;
    }
    FAIL("not declared: " << path);
    return ParamDesc{};
  };
  const auto folder = param_from_json(describe(desc("recording.folder")));
  CHECK(folder.type == ParamType::Text);
  CHECK(folder.path_kind == "folder");
  CHECK(folder.file_types.empty());
  const auto file = param_from_json(describe(desc("x.model_file")));
  CHECK(file.path_kind == "file");
  CHECK(file.file_types == std::vector<std::string>{"onnx"});
  const nlohmann::json text = describe(desc("recording.participant"));
  CHECK_FALSE(text.contains("path_kind"));
  CHECK_FALSE(text.contains("file_types"));
}

TEST_CASE("settings: a declaration goes to JSON and back") {
  ParamDesc d;
  d.path = "ui.zoom";
  d.label = "Zoom";
  d.type = ParamType::Int;
  d.default_value = std::int64_t{3};
  d.min = 1;
  d.max = 8;
  d.units = "x";
  d.help = "How much";
  d.live = Live::Idle;
  d.preview = "threshold-below";
  const nlohmann::json j = describe(d);
  CHECK(j["type"] == "int");
  CHECK(j["range"] == nlohmann::json::array({1.0, 8.0}));
  const ParamDesc back = param_from_json(j);
  CHECK(back.path == d.path);
  CHECK(back.label == d.label);
  CHECK(back.type == d.type);
  CHECK(back.default_value == d.default_value);
  CHECK(back.min == d.min);
  CHECK(back.max == d.max);
  CHECK(back.units == d.units);
  CHECK(back.help == d.help);
  CHECK(back.live == d.live);
  CHECK(back.preview == d.preview);

  ParamDesc c;
  c.path = "ui.order";
  c.type = ParamType::Choice;
  c.default_value = std::string("b");
  c.choices = {"a", "b"};
  const ParamDesc cb = param_from_json(describe(c));
  CHECK(cb.choices == c.choices);
  CHECK(cb.default_value == c.default_value);

  CHECK(cb.path_kind.empty());

  CHECK_THROWS_AS(param_from_json(nlohmann::json{{"path", "x"}}), std::invalid_argument);
  CHECK_THROWS_AS(param_from_json(nlohmann::json{{"path", "x"}, {"type", "colour"}}), std::invalid_argument);
}

namespace {
std::int64_t int_of(const Settings& s, const std::string& path) { return std::get<std::int64_t>(s.snapshot()->value(s.index_of(path))); }
double double_of(const Settings& s, const std::string& path) { return std::get<double>(s.snapshot()->value(s.index_of(path))); }
GroupDesc rectangle(const std::string& path) {
  GroupDesc g;
  g.path = path;
  g.kind = GroupKind::Rectangle;
  g.label = "Region";
  g.parts = {{"x", path + ".x"}, {"y", path + ".y"}, {"width", path + ".width"}, {"height", path + ".height"}};
  g.named = {{std::int64_t{0}, "Automatic"}};
  return g;
}
}  // namespace

TEST_CASE("groups: settings that are one thing, changed as one (UI-SPEC 13.3)") {
  Settings s;
  for (const char* part : {"x", "y", "width", "height"}) s.declare_int(std::string("r.") + part, 0, 0, 1000, "px", "");
  s.declare_group(rectangle("r"));
  for (const auto& d : s.descriptors()) {
    REQUIRE(d.group);
    CHECK(d.group->path == "r");
    CHECK(d.group->kind == GroupKind::Rectangle);
  }
  CHECK(s.descriptors()[2].part == "width");
  // Declared again (each step that shares settings declares their groups): nothing new.
  const auto schema = s.snapshot()->schema();
  s.declare_group(rectangle("r"));
  CHECK(s.snapshot()->schema() == schema);
  GroupDesc bad = rectangle("r");
  bad.parts.emplace_back("z", "r.z");
  CHECK_THROWS_AS(s.declare_group(bad), std::invalid_argument);

  // One change: one version, one notice with every value.
  std::vector<SettingsChange> changes;
  s.on_change([&](const SettingsChange& c) { changes.push_back(c); });
  const auto version = s.snapshot()->version();
  REQUIRE(s.set({{"r.x", std::int64_t{10}}, {"r.y", std::int64_t{20}}, {"r.width", std::int64_t{300}}, {"r.height", std::int64_t{200}}})
              .empty());
  CHECK(s.snapshot()->version() == version + 1);
  REQUIRE(changes.size() == 1);
  CHECK(changes[0].values.size() == 4);
  // All or none: a bad value changes nothing, and says which.
  const std::string err = s.set({{"r.x", std::int64_t{11}}, {"r.width", std::int64_t{5000}}});
  CHECK(err.find("r.width") != std::string::npos);
  CHECK(int_of(s, "r.x") == 10);
  CHECK(s.set({{"no.such", std::int64_t{1}}}) == "unknown setting no.such");
  // Nothing different: no change.
  REQUIRE(s.set({{"r.x", std::int64_t{10}}}).empty());
  CHECK(changes.size() == 1);

  // An edit of the group's path is an edit of each part (a dragged rectangle).
  s.begin_edit("r");
  CHECK(s.editing().size() == 4);
  s.end_edit("r");
  CHECK(s.editing().empty());

  // A group's own check, given the parts' values in order.
  for (const char* part : {"x", "y", "width", "height"}) s.declare_int(std::string("q.") + part, 0, 0, 1000, "px", "");
  GroupDesc q = rectangle("q");
  q.check = [](const std::vector<Value>& v) {
    return std::get<std::int64_t>(v[0]) + std::get<std::int64_t>(v[2]) > 640 ? std::string("is off the sensor") : std::string();
  };
  s.declare_group(q);
  CHECK(s.set({{"q.x", std::int64_t{600}}, {"q.width", std::int64_t{100}}}) == "q is off the sensor");
  CHECK(s.set({{"q.x", std::int64_t{500}}, {"q.width", std::int64_t{100}}}).empty());
}

TEST_CASE("groups: a range keeps its smallest at most its largest; per-eye parts make a group per eye") {
  Settings s;
  ParamDesc lo;
  lo.path = "p.min_radius";
  lo.type = ParamType::Double;
  lo.default_value = 4.0;
  lo.min = 1;
  lo.max = 400;
  ParamDesc hi = lo;
  hi.path = "p.max_radius";
  hi.default_value = 80.0;
  s.declare_per_eye(lo);
  s.declare_per_eye(hi);
  GroupDesc g;
  g.path = "p.size";
  g.kind = GroupKind::Range;
  g.parts = {{"min", "p.min_radius"}, {"max", "p.max_radius"}};
  s.declare_group(g);
  const auto descs = s.descriptors();  // a copy: Settings gives them by value
  const auto& right = descs[static_cast<std::size_t>(s.index_of("p.max_radius.right"))];
  REQUIRE(right.group);
  CHECK(right.group->path == "p.size.right");
  CHECK(right.group->base == "p.size");
  CHECK(right.group->parts[1].second == "p.max_radius.right");
  CHECK(right.part == "max");
  // Together, the range is checked; one at a time (a profile loading), each end only by its own range.
  CHECK(s.set({{"p.min_radius.left", 90.0}}) == "p.size.left: the smallest must not be above the largest");
  CHECK(s.set({{"p.min_radius.left", 90.0}, {"p.max_radius.left", 120.0}}).empty());
  CHECK(double_of(s, "p.max_radius.left") == 120.0);
  CHECK(s.set("p.min_radius.right", 100.0).empty());
  // A base path in a change sets both eyes.
  CHECK(s.set({{"p.max_radius", 200.0}}).empty());
  CHECK(double_of(s, "p.max_radius.right") == 200.0);
  // Its edit and a reset by the base path cover both eyes' parts.
  s.begin_edit("p.size");
  CHECK(s.editing().size() == 4);
  s.end_edit("p.size");
  CHECK(s.editing().empty());

  // An eye's other view, its smallest declared by one step before another declares its largest:
  // that view's group waits until it's declared again.
  auto desc = [&](const std::string& path) -> ParamDesc {  // a copy: Settings gives them by value
    return s.descriptors()[static_cast<std::size_t>(s.index_of(path))];
  };
  {
    Settings::ViewScope scope(0, 1);
    s.declare_per_eye(lo);  // p.min_radius.left_2
  }
  s.declare_group(g);
  CHECK_FALSE(desc("p.min_radius.left_2").group);
  {
    Settings::ViewScope scope(0, 1);
    s.declare_per_eye(hi);  // p.max_radius.left_2
  }
  s.declare_group(g);
  REQUIRE(desc("p.min_radius.left_2").group);
  CHECK(desc("p.min_radius.left_2").group->path == "p.size.left_2");
}

TEST_CASE("settings: typed numbers, named values and groups go to JSON and back") {
  ParamDesc port;
  port.path = "remote.port";
  port.type = ParamType::Int;
  port.default_value = std::int64_t{9010};
  port.min = 1;
  port.max = 65535;
  port.typed = true;
  port.named = {{std::int64_t{0}, "Any"}};
  const nlohmann::json j = describe(port);
  CHECK(j["typed"] == true);
  CHECK(j["named"] == nlohmann::json::array({{{"value", 0}, {"words", "Any"}}}));
  const ParamDesc back = param_from_json(j);
  CHECK(back.typed);
  CHECK(back.named == port.named);
  CHECK_FALSE(describe(ParamDesc{}).contains("typed"));
  // A text that's a list of points says its fields.
  ParamDesc lights;
  lights.path = "rig.test_points";
  lights.type = ParamType::Text;
  lights.default_value = std::string();
  lights.units = "mm";
  lights.points = {"forward", "left", "up"};
  CHECK(describe(lights)["points"] == nlohmann::json::array({"forward", "left", "up"}));
  CHECK(param_from_json(describe(lights)).points == lights.points);
  CHECK_FALSE(describe(ParamDesc{}).contains("points"));

  Settings s;
  for (const char* part : {"x", "y", "width", "height"}) s.declare_int(std::string("eyes.left.") + part, 0, 0, 1000, "px", "");
  GroupDesc g = rectangle("eyes.left");
  g.eye_camera = 0;
  s.declare_group(g);
  const nlohmann::json w = describe(s.descriptors()[2]);
  CHECK(w["part"] == "width");
  CHECK(w["group"]["path"] == "eyes.left");
  CHECK(w["group"]["kind"] == "rectangle");
  CHECK(w["group"]["eye_camera"] == "left");
  CHECK(w["group"]["parts"][3] == nlohmann::json{{"part", "height"}, {"path", "eyes.left.height"}});
  CHECK(w["group"]["named"][0]["words"] == "Automatic");
  const ParamDesc d = param_from_json(w);
  REQUIRE(d.group);
  CHECK(d.part == "width");
  CHECK(d.group->kind == GroupKind::Rectangle);
  CHECK(d.group->eye_camera == 0);
  CHECK(d.group->parts == g.parts);
  CHECK(d.group->named == g.named);
  CHECK_THROWS_AS(group_kind_from_string("circle"), std::invalid_argument);
}

TEST_CASE("a setting that went on purpose loads from an older file as no problem, and only that one") {
  Settings s;
  s.declare_double("pipeline.pupil.threshold", 60, 0, 255, "gray level", "");
  // pipeline.pupil.min_radius went (D590): the smallest pupil is the subject's kind of eye's. A profile of release 0.2 names it, for each eye and view.
  const auto problems = s.load_json(nlohmann::json{{"pipeline.pupil.min_radius.left", 0.18},
                                                   {"pipeline.pupil.min_radius.right_2", 0.75},
                                                   {"pipeline.pupil.min_radius", 0.18},
                                                   {"pipeline.pupil.threshold", 40.0}},
                                    ChangeOrigin::Profile);
  CHECK(problems.empty());
  CHECK(s.to_json().at("pipeline.pupil.threshold") == 40.0);
  // A name that only starts like it, or a setting nobody had, is still unknown.
  CHECK(s.load_json(nlohmann::json{{"pipeline.pupil.min_radiusx", 1.0}}, ChangeOrigin::Profile).size() == 1);
  CHECK(s.load_json(nlohmann::json{{"pipeline.pupil.no_such", 1.0}}, ChangeOrigin::Profile).size() == 1);
}
