// The output store (PLUGINS-SPEC 3.10): generated types, layouts, the load check, samples.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "openiris/output_store.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/settings.hpp"
#include "test_family.hpp"

using namespace oi;
using Catch::Matchers::ContainsSubstring;
namespace fs = std::filesystem;

namespace {

// A profile's plugins, declared in the order they run, as the core will declare them.
struct TestProfile {
  Settings settings;
  std::vector<ComponentDeclaration> plugins;

  void add(const std::string& name, const std::function<void(Declarations&)>& declare, bool analysis = false) {
    Declarations d(settings, "test." + name + ".", name, static_cast<int>(plugins.size()), analysis);
    declare(d);
    plugins.push_back(d.take());
  }
};

std::vector<std::string> problems_of(const TestProfile& p) {
  try {
    (void)SampleLayout::build(p.plugins, {Eye::Left, Eye::Right});
  } catch (const LayoutError& e) {
    return e.problems();
  }
  return {};
}

const FieldColumn& column(const SampleLayout& layout, const std::string& id, int instance, const std::string& path) {
  for (const auto& c : layout.field_table()) {
    if (c.output->id == id && c.instance == instance && c.path == path) return c;
  }
  FAIL("no column " << id << " #" << instance << " " << path);
  throw std::logic_error("unreachable");
}

// The usual desktop pipeline, plus gaze and head: handles kept as a plugin would keep them.
struct Pipeline {
  TestProfile profile;
  Out<out::PupilApproxCenter> approx;
  Out<out::Glints> glints;
  Out<out::PupilCenter> center;
  Out<out::PupilContour> contour;
  Out<out::EyeAngles> gaze;
  Out<out::HeadOrientation> head;
  In<out::PupilApproxCenter> approx_in;
  In<out::Glints> glints_in;
  In<out::PupilCenter> center_in;
  In<out::PupilEllipse> ellipse_in;  // "can use", provided by nobody
  SampleLayoutPtr layout;

  Pipeline() {
    profile.add("head.tracker", [&](Declarations& d) { head = d.provide<out::HeadOrientation>(); });
    profile.add("pupil.approx", [&](Declarations& d) { approx = d.provide<out::PupilApproxCenter>(); });
    profile.add("oi.glints.blob", [&](Declarations& d) {
      d.can_use<out::PupilApproxCenter>("Where to search.");
      glints = d.provide<out::Glints>();
    });
    profile.add("oi.pupil.centroid", [&](Declarations& d) {
      approx_in = d.require<out::PupilApproxCenter>();
      glints_in = d.can_use<out::Glints>();
      ellipse_in = d.can_use<out::PupilEllipse>();
      center = d.provide<out::PupilCenter>();
      contour = d.provide<out::PupilContour>();
    });
    profile.add("oi.gaze.regression", [&](Declarations& d) {
      center_in = d.require<out::PupilCenter>();
      (void)d.can_use<out::GazeRegressionModel>();
      gaze = d.provide<out::EyeAngles>();
    });
    layout = SampleLayout::build(profile.plugins, {Eye::Left, Eye::Right});
  }
};

}  // namespace

TEST_CASE("the catalog has the core's measures first, then the plugins' when they load") {
  load_plugins();
  auto measures_in = [](const fs::path& folder) {
    std::set<std::string> ids;
    for (const auto& e : fs::recursive_directory_iterator(folder)) {
      if (e.path().extension() != ".json") continue;
      std::ifstream in(e.path());
      const auto j = nlohmann::json::parse(in);
      if (j.value("kind", "") == "measure") ids.insert(j.at("id").get<std::string>());
    }
    return ids;
  };
  const std::set<std::string> core = measures_in(fs::path(OPENIRIS_SOURCE_DIR) / "docs" / "outputs");
  const auto all = OutputCatalog::instance().all();
  std::set<std::string> registered;
  for (std::size_t i = 0; i < all.size(); ++i) {
    registered.insert(all[i]->id);
    REQUIRE(all[i]->index == static_cast<int>(i));
    REQUIRE(nlohmann::json::parse(all[i]->json).at("id") == all[i]->id);
    // The core's come first, in the order of their IDs.
    if (i < core.size()) REQUIRE(OutputCatalog::instance().source_of(*all[i]) == "core");
  }
  for (const auto& id : core) REQUIRE(registered.count(id) == 1);
  // A plugin's own outputs are there once its code is: the varjo plugin's, linked into the tests.
  if (fs::is_directory(fs::path(OPENIRIS_SOURCE_DIR) / "plugins" / "varjo" / "outputs") && registered.count("varjo/eye") == 1) {
    REQUIRE(OutputCatalog::instance().source_of(*OutputCatalog::instance().find("varjo/eye")) != "core");
  }
  REQUIRE(OutputCatalog::instance().find("oi/pupil/center") == &out::PupilCenter::def());
  REQUIRE(OutputCatalog::instance().find("oi/nothing") == nullptr);
  // The face's outputs are MediaPipe's, a library of their own compiled into the core (D508): no oi/ alias.
  REQUIRE(OutputCatalog::instance().find("mediapipe/face/detection") == &out::mediapipe::FaceDetection::def());
  REQUIRE(OutputCatalog::instance().find("oi/face/detection") == nullptr);
}

TEST_CASE("an output ID means one thing: the same definition again is the same output, another is refused") {
  OutputDef mine = out::PupilCenter::make();
  REQUIRE(mine.index == -1);
  // The same definition, from another source: the one already there.
  REQUIRE(&OutputCatalog::instance().intern(mine, "a module") == &out::PupilCenter::def());
  // A module can't put a new output in oi/, whatever its family.
  declare_test_family();
  OutputDef stray = out::PupilCenter::make();
  stray.id = "oi/test/stray";
  REQUIRE_THROWS_WITH(OutputCatalog::instance().add({stray}, "a module"), ContainsSubstring("can't define an oi/ output"));
  REQUIRE(OutputCatalog::instance().find("oi/test/stray") == nullptr);
  // A new library: registered once; the same ID with other fields is refused, naming both.
  OutputDef score = out::PupilCenter::make();
  score.id = "test_catalog/test/score";
  OutputCatalog::instance().add({score}, "first");
  const OutputDef* there = OutputCatalog::instance().find("test_catalog/test/score");
  REQUIRE(there != nullptr);
  REQUIRE(OutputCatalog::instance().source_of(*there) == "first");
  OutputDef other = out::PupilSize::make();
  other.id = "test_catalog/test/score";
  try {
    OutputCatalog::instance().add({other}, "second");
    FAIL("a clash was registered");
  } catch (const OutputClash& e) {
    const std::string what = e.what();
    REQUIRE(what.find("test_catalog/test/score is defined differently by first") != std::string::npos);
    REQUIRE(what.find("and second") != std::string::npos);
  }
  // All or none: a clash keeps the others of the same source out too.
  OutputDef fresh = out::PupilCenter::make();
  fresh.id = "test_catalog/test/fresh";
  REQUIRE_THROWS_AS(OutputCatalog::instance().add({fresh, other}, "third"), OutputClash);
  REQUIRE(OutputCatalog::instance().find("test_catalog/test/fresh") == nullptr);
}

TEST_CASE("a definition goes to JSON and back, and the one read lays out without its C++ type") {
  const nlohmann::json j = output_def_json(out::Glints::def());
  OutputDef back = output_def_from_json(j);
  REQUIRE(back.id == "oi/glints");
  REQUIRE(back.hash == out::Glints::kHash);
  REQUIRE(back.size == sizeof(out::Glints));
  REQUIRE(back.init == nullptr);
  REQUIRE(back.fields.size() == 1);
  REQUIRE(back.fields[0].items.size() == 2);
  REQUIRE(back.fields[0].item_size == sizeof(out::Glints::GlintsItem));
  REQUIRE_THROWS_AS(output_def_from_json(nlohmann::json::object()), std::invalid_argument);

  // Registered under a library and a family of its own, as a recording of the output of a module that
  // is not loaded would bring it (its family is that module's, declared where the recording was
  // made): its empty value is what the generated type starts as.
  back.id = "test_json/not_loaded/glints";
  REQUIRE(FamilyRegistry::instance().declared_by("not_loaded").empty());
  OutputCatalog::instance().add_carried({back}, "a recording");
  const OutputDef* d = OutputCatalog::instance().find("test_json/not_loaded/glints");
  REQUIRE(d != nullptr);
  ComponentDeclaration p;
  p.step = "standin";
  p.provides.push_back({d, ""});
  const auto layout = SampleLayout::build({p}, {Eye::Left, Eye::Right});
  const auto block = SampleBlock::make(layout);
  const out::Glints empty;
  const SampleLayout::Entry* e = layout->entry(d->index);
  REQUIRE(e != nullptr);
  const std::byte* value = block->data() + e->offset + sizeof(SlotHeader);
  REQUIRE(std::memcmp(value, &empty.glints.count, sizeof empty.glints.count) == 0);
  // As stored (read_number says NaN for any item past the count, whatever is there).
  int checked = 0;
  for (const FieldColumn& c : layout->field_table()) {
    if (c.output != d || c.instance != 0) continue;
    if (c.path == "glints[0].position.x") {
      double x = 0;
      std::memcpy(&x, block->data() + c.offset, sizeof x);
      REQUIRE(std::isnan(x));
      ++checked;
    }
    if (c.path == "glints[" + std::to_string(kMaxLights - 1) + "].size") {
      double size = 0;
      std::memcpy(&size, block->data() + c.offset, sizeof size);
      REQUIRE(std::isnan(size));
      ++checked;
    }
  }
  REQUIRE(checked == 2);
}

TEST_CASE("generated types start empty and describe their fields") {
  const out::PupilCenter c;
  REQUIRE(std::isnan(c.center.x));
  REQUIRE(std::string(out::PupilCenter::kId) == "oi/pupil/center");
  REQUIRE(out::PupilCenter::kScope == Scope::View);
  REQUIRE(out::EyeAngles::kScope == Scope::Eye);
  REQUIRE(out::HeadOrientation::kScope == Scope::Frame);

  const out::Glints g;
  REQUIRE(g.glints.count == 0);
  REQUIRE(std::isnan(g.glints.items[kMaxLights - 1].size));
  REQUIRE(std::isnan(g.glints.items[0].position.x));
  const OutputDef& gd = out::Glints::def();
  REQUIRE(gd.fields.size() == 1);
  REQUIRE(gd.fields[0].type == FieldType::List);
  REQUIRE(gd.fields[0].capacity == kMaxLights);  // an item per light, the rig's limit: not a number of the definition's own
  REQUIRE(gd.fields[0].size_setting == "max_count");
  REQUIRE(gd.fields[0].by_light_setting == "search");
  REQUIRE(gd.fields[0].by_light_value == "model");
  REQUIRE(gd.fields[0].items[1].units == "px²");  // the size is the area
  REQUIRE(gd.fields[0].item_size == sizeof(out::Glints::GlintsItem));
  REQUIRE(gd.fields[0].items.size() == 2);

  const out::PupilContour pc;
  REQUIRE(pc.contour.radii.size() == 128);
  REQUIRE(std::isnan(pc.contour.radii[127]));
  REQUIRE(out::PupilContour::def().fields[0].units_of("origin.x") == "px");  // by part: the origin and the radii are pixels
  REQUIRE(out::PupilContour::def().fields[0].sign_of("origin.y") == "+ down");
  REQUIRE(out::PupilContour::def().fields[0].sign_of("count") == "none");
  // The hash covers the fields and the scope: two different definitions differ.
  REQUIRE(out::PupilCenter::kHash != out::IrisCenter::kHash);
}

TEST_CASE("a layout gives each output a slot per view, per eye or per frame") {
  Pipeline p;
  const SampleLayout& l = *p.layout;
  REQUIRE(l.entry(out::PupilCenter::def().index)->count == 2);
  REQUIRE(l.entry(out::EyeAngles::def().index)->count == 2);
  REQUIRE(l.entry(out::HeadOrientation::def().index)->count == 1);
  REQUIRE(l.entry(out::PupilEllipse::def().index) == nullptr);
  REQUIRE(l.entry(out::PupilCenter::def().index)->producer == 3);
  REQUIRE(l.producers().at(3) == "oi.pupil.centroid");
  REQUIRE(l.size() % 64 == 0);
  for (const auto& e : l.entries()) {
    REQUIRE(e.offset % 16 == 0);
    REQUIRE(e.stride >= sizeof(SlotHeader) + e.def->size);
    REQUIRE(e.offset + e.stride * static_cast<std::size_t>(e.count) <= l.size());
  }
  // Three views (two cameras on the left eye): view outputs get three slots, eye outputs two.
  const auto three = SampleLayout::build(p.profile.plugins, {Eye::Left, Eye::Left, Eye::Right});
  REQUIRE(three->entry(out::PupilCenter::def().index)->count == 3);
  REQUIRE(three->entry(out::EyeAngles::def().index)->count == 2);
}

TEST_CASE("the load check names every problem in the profile") {
  SECTION("two producers of one output: allowed, each laid out (PLUGINS-SPEC 18.6)") {
    TestProfile p;
    p.add("webcam.face.mediapipe", [](Declarations& d) { d.provide<out::HeadOrientation>(); });
    p.add("head.tracker", [](Declarations& d) { d.provide<out::HeadOrientation>(); });
    REQUIRE(problems_of(p).empty());
  }
  SECTION("one plugin providing an output twice") {
    TestProfile p;
    p.add("twice", [](Declarations& d) {
      d.provide<out::HeadOrientation>();
      d.provide<out::HeadOrientation>();
    });
    REQUIRE(problems_of(p) == std::vector<std::string>{"twice provides oi/head/orientation twice"});
  }
  SECTION("an input nothing provides") {
    TestProfile p;
    p.add("oi.pupil.centroid", [](Declarations& d) {
      d.require<out::PupilApproxCenter>();
      d.can_use<out::Glints>();  // fine: only "can use"
    });
    REQUIRE(problems_of(p) == std::vector<std::string>{"oi.pupil.centroid needs oi/pupil_approx/center: no step in the profile provides it"});
  }
  SECTION("an input from a plugin that runs after: no loops") {
    TestProfile p;
    p.add("oi.pupil.centroid", [](Declarations& d) {
      d.require<out::PupilApproxCenter>();
      d.can_use<out::Glints>();
    });
    p.add("pupil.approx", [](Declarations& d) { d.provide<out::PupilApproxCenter>(); });
    p.add("oi.glints.blob", [](Declarations& d) { d.provide<out::Glints>(); });
    const auto problems = problems_of(p);
    REQUIRE(problems.size() == 2);
    REQUIRE(problems[0] == "oi.pupil.centroid needs oi/pupil_approx/center, but pupil.approx, which provides it, runs after it");
    REQUIRE(problems[1] == "oi.pupil.centroid can use oi/glints, but oi.glints.blob, which provides it, runs after it");
  }
  SECTION("an analysis output read by a stage") {
    TestProfile p;
    p.add("oi.pupil.centroid", [](Declarations& d) { d.require<out::TorsionAngle>(); });
    p.add("torsion.analysis", [](Declarations& d) { d.provide<out::TorsionAngle>(); }, true);
    REQUIRE(problems_of(p).size() == 1);
  }
  SECTION("the same output twice, or reading one's own output") {
    TestProfile p;
    p.add("x", [](Declarations& d) {
      d.provide<out::PupilCenter>();
      d.provide<out::PupilCenter>();
      d.require<out::PupilCenter>();
    });
    REQUIRE(problems_of(p) == std::vector<std::string>{"x provides oi/pupil/center twice", "x reads oi/pupil/center, which it provides itself"});
  }
  SECTION("a model: from the step that fits it, one that runs later too; one step fits each (PLUGINS-SPEC 3.3)") {
    TestProfile p;
    p.add("oi.pupil.centroid", [](Declarations& d) { (void)d.can_use<out::EyeModel>(); });
    p.add("oi.gaze.eye_model", [](Declarations& d) { (void)d.provide<out::EyeModel>(); });
    REQUIRE(problems_of(p).empty());
    // Not in the sample: no slot, no column.
    const auto layout = SampleLayout::build(p.plugins, {Eye::Left, Eye::Right});
    for (const auto& e : layout->entries()) CHECK(e.def->in_sample());
    p.add("other.gaze.eye_model", [](Declarations& d) { (void)d.provide<out::EyeModel>(); });
    REQUIRE(problems_of(p) ==
            std::vector<std::string>{"oi.gaze.eye_model and other.gaze.eye_model both fit Eye model (oi/eye/model): one step in a profile fits a model"});
  }
  SECTION("a model a step needs that nothing fits") {
    TestProfile p;
    p.add("oi.head.slip", [](Declarations& d) { (void)d.require<out::EyeModel>(); });
    REQUIRE(problems_of(p) == std::vector<std::string>{"oi.head.slip needs oi/eye/model: no step in the profile provides it"});
  }
  SECTION("the message lists them all") {
    TestProfile p;
    p.add("a", [](Declarations& d) { d.require<out::IrisCenter>(); });
    p.add("b", [](Declarations& d) { d.require<out::IrisEllipse>(); });
    try {
      (void)SampleLayout::build(p.plugins, {Eye::Left, Eye::Right});
      FAIL("no error");
    } catch (const LayoutError& e) {
      REQUIRE(std::string(e.what()) ==
              "a needs oi/iris/center: no step in the profile provides it\nb needs oi/iris/ellipse: no step in the profile provides it");
    }
  }
}

TEST_CASE("steps write and read through their handles; a sample starts empty") {
  Pipeline p;
  SamplePool pool(p.layout, 2);
  SampleRef ref = pool.acquire();
  SampleBlock& b = *ref.writable();
  b.info.frame_number = 1000;

  REQUIRE(b.get(p.approx_in, 0).status() == Status::NotMeasured);
  REQUIRE(std::isnan(b.get(p.approx_in, 0)->center.x));
  REQUIRE(b.read<out::HeadOrientation>().header->producer == SlotHeader::kNoProducer);

  b.set(p.approx, 0, {.center = {10.5, 20.25}}, Status::Good, 0.9);
  const auto a = b.get(p.approx_in, 0);
  REQUIRE(a.good());
  REQUIRE(a->center.x == 10.5);
  REQUIRE(a->center.y == 20.25);
  REQUIRE(a.header->producer == 1);
  REQUIRE(a.header->quality == Catch::Approx(0.9));
  REQUIRE_FALSE(b.get(p.approx_in, 1).good());  // the other view is untouched

  auto& g = b.write(p.glints, 1, Status::Good);
  g.glints.count = 1;
  g.glints.items[0].position = {3, 4};
  REQUIRE(b.get(p.glints_in, 1)->glints.items[0].position.y == 4);

  // A "can use" input that nothing in the profile provides reads as absent.
  REQUIRE_FALSE(b.get(p.ellipse_in, 0));
  REQUIRE(b.get(p.ellipse_in, 0).status() == Status::NotMeasured);
  // Only the plugin that provides an output can write it, and only its instances.
  REQUIRE_THROWS_AS(b.write(Out<out::PupilCenter>{}, 0, Status::Good), std::logic_error);
  REQUIRE_THROWS_AS(b.write(p.center, 2, Status::Good), std::logic_error);
  REQUIRE_THROWS_AS(b.write(p.center, -1, Status::Good), std::logic_error);

  b.clear();
  REQUIRE(b.get(p.approx_in, 0).status() == Status::NotMeasured);
  REQUIRE(std::isnan(b.get(p.approx_in, 0)->center.x));
  REQUIRE(b.get(p.glints_in, 1)->glints.count == 0);
  REQUIRE(b.info.frame_number == 0);
}

TEST_CASE("a list output reads by ID as its first item's point (the glints': P1, the one a preview is centered on)") {
  Pipeline p;
  const auto b = SampleBlock::make(p.layout);
  REQUIRE_FALSE(read_point(*b, "oi/glints", Eye::Right));  // not measured
  auto& g = b->write(p.glints, 1, Status::Good);
  REQUIRE_FALSE(read_point(*b, "oi/glints", Eye::Right));  // measured, none found
  g.glints.count = 2;
  g.glints.items[0].position = {30.5, 40};
  g.glints.items[1].position = {99, 99};
  const auto first = read_point(*b, "oi/glints", Eye::Right);
  REQUIRE(first);
  REQUIRE(first->x == 30.5);
  REQUIRE(first->y == 40);
  REQUIRE_FALSE(read_point(*b, "oi/glints", Eye::Left));  // the other eye's view
}

TEST_CASE("a point output reads by ID, for an eye, when measured") {
  Pipeline p;
  const auto b = SampleBlock::make(p.layout);
  REQUIRE_FALSE(read_point(*b, "oi/pupil/center", Eye::Right));  // not measured
  b->set(p.center, 1, {.center = {12.5, 7}}, Status::Good);
  const auto c = read_point(*b, "oi/pupil/center", Eye::Right);
  REQUIRE(c);
  REQUIRE(c->x == 12.5);
  REQUIRE(c->y == 7);
  REQUIRE_FALSE(read_point(*b, "oi/pupil/center", Eye::Left));  // the other eye's view
  b->set(p.center, 0, {.center = {1, 2}}, Status::NoPupil);
  REQUIRE_FALSE(read_point(*b, "oi/pupil/center", Eye::Left));  // not good
  REQUIRE_FALSE(read_point(*b, "oi/pupil/ellipse", Eye::Right));  // nobody provides it
  REQUIRE_FALSE(read_point(*b, "no/such/output", Eye::Right));
}

TEST_CASE("samples come from a pool, are shared by reference, and come back empty") {
  Pipeline p;
  SamplePool pool(p.layout, 2);
  REQUIRE(pool.capacity() == 2);
  SampleRef a = pool.acquire();
  SampleRef b = pool.acquire();
  REQUIRE(a);
  REQUIRE(b);
  REQUIRE_FALSE(pool.acquire());  // all in use: the caller counts a drop
  a.writable()->set(p.center, 0, {.center = {1, 2}}, Status::Good);
  {
    SampleRef shared = a;  // a consumer holds it
    REQUIRE(a.use_count() == 2);
    a.reset();
    REQUIRE(pool.available() == 0);
    REQUIRE(shared->get(p.center_in, 0)->center.x == 1);
  }
  REQUIRE(pool.available() == 1);
  SampleRef c = pool.acquire();
  REQUIRE(c->get(p.center_in, 0).status() == Status::NotMeasured);
  REQUIRE(std::isnan(c->get(p.center_in, 0)->center.x));
}

TEST_CASE("the field table finds every number of every output") {
  Pipeline p;
  const SampleLayout& l = *p.layout;
  SamplePool pool(p.layout, 1);
  SampleRef ref = pool.acquire();
  SampleBlock& b = *ref.writable();

  // Every instance has its status and quality, then its fields.
  int statuses = 0;
  for (const auto& c : l.field_table()) statuses += c.path == "status";
  int instances = 0;
  for (const auto& e : l.entries()) instances += e.count;
  REQUIRE(statuses == instances);

  b.set(p.approx, 1, {.center = {7, 8}}, Status::Good);
  REQUIRE(read_number(b, column(l, "oi/pupil_approx/center", 1, "center.x")) == 7);
  REQUIRE(read_number(b, column(l, "oi/pupil_approx/center", 1, "center.y")) == 8);
  REQUIRE(read_number(b, column(l, "oi/pupil_approx/center", 1, "status")) == static_cast<double>(Status::Good));
  REQUIRE(read_number(b, column(l, "oi/pupil_approx/center", 0, "status")) == static_cast<double>(Status::NotMeasured));
  REQUIRE(std::isnan(read_number(b, column(l, "oi/pupil_approx/center", 0, "center.x"))));
  // Which eye each instance is about: views by their eye, eye outputs by eye, the frame's none.
  REQUIRE(column(l, "oi/pupil/center", 1, "center.x").eye == 1);
  REQUIRE(column(l, "oi/eye/angles", 0, "h").eye == 0);
  REQUIRE(column(l, "oi/head/orientation", 0, "quaternion.w").eye == -1);
  REQUIRE(column(l, "oi/pupil/center", 0, "center.x").units == "px");

  // List items: in use while their index is below the count.
  auto& g = b.write(p.glints, 0, Status::Good);
  g.glints.count = 1;
  g.glints.items[0].position = {1.5, 2.5};
  g.glints.items[0].size = 3;
  g.glints.items[1].position = {9, 9};  // beyond the count: unused
  REQUIRE(read_number(b, column(l, "oi/glints", 0, "glints.count")) == 1);
  REQUIRE(read_number(b, column(l, "oi/glints", 0, "glints[0].position.x")) == 1.5);
  REQUIRE(read_number(b, column(l, "oi/glints", 0, "glints[0].size")) == 3);
  REQUIRE(std::isnan(read_number(b, column(l, "oi/glints", 0, "glints[1].position.x"))));
  REQUIRE(column(l, "oi/glints", 0, "glints[7].size").item == 7);
  REQUIRE(column(l, "oi/glints", 0, "glints[7].size").units == "px²");
  REQUIRE(column(l, "oi/glints", 0, "glints[" + std::to_string(kMaxLights - 1) + "].size").item == kMaxLights - 1);

  // Arrays: one column with a length; values beyond the count are unused.
  auto& c = b.write(p.contour, 0, Status::Good);
  c.contour.origin = {50, 60};
  c.contour.count = 32;
  for (int i = 0; i < 32; ++i) c.contour.radii[static_cast<std::size_t>(i)] = static_cast<float>(20 + i);
  const FieldColumn& radii = column(l, "oi/pupil/contour", 0, "contour.radii");
  REQUIRE(radii.length == 128);
  REQUIRE(radii.scalar == ScalarType::Float32);
  REQUIRE(read_number(b, radii, 0) == 20);
  REQUIRE(read_number(b, radii, 31) == 51);
  REQUIRE(std::isnan(read_number(b, radii, 32)));
  REQUIRE(read_number(b, column(l, "oi/pupil/contour", 0, "contour.origin.y")) == 60);

  b.set(p.head, 0, {.quaternion = {.w = 0.5, .x = 0.25, .y = 0.125, .z = 0.0625}}, Status::Good);
  REQUIRE(read_number(b, column(l, "oi/head/orientation", 0, "quaternion.w")) == 0.5);
  REQUIRE(read_number(b, column(l, "oi/head/orientation", 0, "quaternion.z")) == 0.0625);
}

TEST_CASE("declarations keep what the help shows") {
  Pipeline p;
  const ComponentDeclaration& glints = p.profile.plugins.at(2);
  REQUIRE(glints.step == "oi.glints.blob");
  REQUIRE(glints.inputs.size() == 1);
  REQUIRE_FALSE(glints.inputs[0].required);
  REQUIRE(glints.inputs[0].note == "Where to search.");
  REQUIRE(glints.provides.at(0).def == &out::Glints::def());
  REQUIRE(p.profile.plugins.at(4).inputs.at(1).def == &out::GazeRegressionModel::def());
}
