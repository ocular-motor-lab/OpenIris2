// Samples in full for remote interfaces (ENGINE-SPEC 5.9): a layout described and rebuilt, a sample
// sent as numbers and read back with the same calls.
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <string>
#include <thread>

#include "openiris/clock.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

namespace {

SampleRef tracked_sample(Tracker& t) {
  t.settings().set("source.cameras.synthetic.frame_rate", 500.0);
  t.commands().invoke("tracking.start");
  const double end = now() + 5.0;
  SampleRef s;
  while (now() < end) {
    s = t.latest_sample();
    if (s && s->read<out::PupilCenter>(Eye::Left).good()) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return s;
}

bool same(double a, double b) { return (std::isnan(a) && std::isnan(b)) || a == b; }

}  // namespace

TEST_CASE("sample codec: a layout described and rebuilt reads a sample sent as numbers the same") {
  Tracker t;
  const SampleRef s = tracked_sample(t);
  REQUIRE(s);
  const Json desc = describe_layout(s->layout());
  CHECK(desc["views"] == Json::array({"left", "right"}));
  CHECK_FALSE(desc["generation"].get<std::string>().empty());
  CHECK(describe_layout(s->layout())["generation"] == desc["generation"]);  // stable
  CHECK(t.commands().invoke("samples.layout")["layout"]["generation"] == desc["generation"]);

  std::vector<std::string> unknown;
  const SampleLayoutPtr mine = layout_from_description(desc, &unknown);
  CHECK(unknown.empty());
  REQUIRE(mine->entries().size() == s->layout().entries().size());

  const Json full = full_sample_json(*s, desc["generation"].get<std::string>());
  CHECK(full["format"] == "float64-zstd");
  const auto back = sample_from_json(full, desc, mine);
  CHECK(back->info.frame_number == s->info.frame_number);
  CHECK(same(back->info.times.arrival, s->info.times.arrival));
  CHECK(back->info.views[0].region == s->info.views[0].region);
  CHECK(back->info.views[0].camera == s->info.views[0].camera);

  // Every number of the field table, the same (the same build: the same field table).
  const auto& a = s->layout().field_table();
  const auto& b = mine->field_table();
  REQUIRE(a.size() == b.size());
  int differ = 0;
  for (std::size_t k = 0; k < a.size(); ++k) {
    for (int i = 0; i < a[k].length; ++i) differ += same(read_number(*s, a[k], i), read_number(*back, b[k], i)) ? 0 : 1;
  }
  CHECK(differ == 0);

  // And what the app reads for its overlays.
  const auto c0 = s->read<out::PupilCenter>(Eye::Left);
  const auto c1 = back->read<out::PupilCenter>(Eye::Left);
  REQUIRE(c1.good());
  CHECK(c1->center.x == c0->center.x);
  CHECK(c1->center.y == c0->center.y);
  const auto k0 = s->read<out::PupilContour>(Eye::Left);
  const auto k1 = back->read<out::PupilContour>(Eye::Left);
  REQUIRE(k0);
  REQUIRE(k1);
  CHECK(k1.header->status == k0.header->status);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("sample codec: an output this build doesn't know is left out, the rest still read") {
  Tracker t;
  const SampleRef s = tracked_sample(t);
  REQUIRE(s);
  Json desc = describe_layout(s->layout());
  std::string changed;
  for (auto& e : desc["entries"]) {
    if (e["id"] == "oi/pupil/size") {
      e["hash"] = "0000000000000000";  // the same ID with other fields: not the same output
      changed = e["id"];
    }
  }
  REQUIRE(changed == "oi/pupil/size");
  std::vector<std::string> unknown;
  const SampleLayoutPtr mine = layout_from_description(desc, &unknown);
  CHECK(unknown == std::vector<std::string>{"oi/pupil/size"});
  const auto back = sample_from_json(full_sample_json(*s, "x"), desc, mine);
  CHECK_FALSE(back->read<out::PupilSize>(Eye::Left));
  REQUIRE(back->read<out::PupilCenter>(Eye::Left).good());
  CHECK(back->read<out::PupilCenter>(Eye::Left)->center.x == s->read<out::PupilCenter>(Eye::Left)->center.x);
  CHECK_THROWS_AS(layout_from_description(Json::object()), std::invalid_argument);
  t.commands().invoke("tracking.stop");
}

TEST_CASE("sample codec: base64 both ways") {
  const std::string text = "OpenIris 2!";
  for (std::size_t n = 0; n <= text.size(); ++n) {
    std::string b64;
    append_base64(b64, text.data(), n);
    const auto back = base64_decode(b64);
    CHECK(std::string(back.begin(), back.end()) == text.substr(0, n));
  }
  std::string b64;
  append_base64(b64, "any carnal pleas", 16);
  CHECK(b64 == "YW55IGNhcm5hbCBwbGVhcw==");
  CHECK_THROWS_AS(base64_decode("not*base64"), std::invalid_argument);
}

TEST_CASE("sample codec: an output this process has no definition of is read from the description") {
  // As a remote interface sees an engine's module output it doesn't have (PLUGINS-SPEC 18.10):
  // here a core output renamed into a library nothing here defines.
  ComponentDeclaration p;
  p.step = "a module's stage";
  p.provides.push_back({&out::PupilCenter::def(), ""});
  const auto layout = SampleLayout::build({p}, {Eye::Left, Eye::Right});
  Json desc = describe_layout(*layout);
  REQUIRE(desc["definitions"].size() == 1);
  desc["definitions"][0]["id"] = "test_remote/center";
  desc["entries"][0]["id"] = "test_remote/center";
  REQUIRE(OutputCatalog::instance().find("test_remote/center") == nullptr);
  std::vector<std::string> unknown;
  const SampleLayoutPtr mine = layout_from_description(desc, &unknown);
  CHECK(unknown.empty());
  const OutputDef* d = OutputCatalog::instance().find("test_remote/center");
  REQUIRE(d != nullptr);
  CHECK(OutputCatalog::instance().source_of(*d) == "remote");
  REQUIRE(mine->entry(d->index) != nullptr);
  CHECK(mine->entry(d->index)->count == 2);

  // One whose ID means something else here is left out, as before.
  Json other = describe_layout(*layout);
  other["definitions"][0]["hash"] = "0000000000000001";
  other["entries"][0]["hash"] = "0000000000000001";
  std::vector<std::string> left_out;
  const SampleLayoutPtr without = layout_from_description(other, &left_out);
  CHECK(left_out == std::vector<std::string>{"oi/pupil/center"});
  CHECK(without->entries().empty());
}
