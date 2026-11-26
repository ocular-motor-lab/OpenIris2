// The other-eyes plugin (docs/spec/SPECIES-SPEC.md): each profile loads, draws its species through the core's renderer, and the pipeline finds the pupil of a
// rhesus, a marmoset, a cat, a ferret, a mouse and a rat at the eye's scaled rig.
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <string>

#include "openiris/clock.hpp"
#include "openiris/outputs.hpp"
#include "openiris/rendered_eye.hpp"
#include "openiris/tracker.hpp"

using namespace oi;

TEST_CASE("other_eyes: every profile loads, draws its species, and the pupil is tracked", "[rendered]") {
  struct Species {
    const char* population;
    const char* title;
  };
  for (const Species& species : {Species{"rhesus-macaque", "rhesus macaque"}, Species{"common-marmoset", "common marmoset"},
                                 Species{"domestic-cat", "domestic cat"}, Species{"ferret", "ferret"}, Species{"mouse", "mouse"}, Species{"rat", "rat"}}) {
    CAPTURE(species.population);
    Tracker t;
    REQUIRE(t.load_profile(std::string("Realistic synthetic eyes, ") + species.title).empty());
    REQUIRE(t.plugin_problems().empty());
    const auto settings = t.settings().to_json();
    REQUIRE(settings["subject.population"] == species.population);
    // The renderer draws the subject's kind of eye: one choice, for what is calibrated and what is drawn.
    auto* source = dynamic_cast<RenderedEyeSource*>(t.source());
    REQUIRE(source);
    CHECK(source->params().population == species.population);
    t.commands().invoke("tracking.start");
    const double start = now();
    while (t.stats().live_processed < 15 && now() - start < 90) sleep_until(now() + 0.05);
    REQUIRE(t.stats().live_processed >= 15);
    const auto sample = t.latest_sample();
    REQUIRE(sample);
    for (const Eye eye : kEyes) {
      const auto pupil = sample->read<out::PupilCenter>(eye);
      INFO(to_string(eye) << " eye");
      REQUIRE(pupil.good());
      CHECK(std::isfinite(pupil->center.x));
      CHECK(std::isfinite(pupil->center.y));
    }
    t.commands().invoke("tracking.stop");
  }
}
