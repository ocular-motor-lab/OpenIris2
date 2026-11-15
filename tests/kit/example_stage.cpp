// The plugin kit's example step (tests/kit, PLUGINS-SPEC 22.2): writes 42 as its own output,
// kit_example/value, for every eye.
#include "example.hpp"

#include <memory>

#include "kit_example/outputs.hpp"  // its own outputs, made by the kit from outputs/
#include "openiris/pipeline.hpp"

namespace kit_example {
namespace {

class ExampleStage : public oi::Stage {
 public:
  [[nodiscard]] std::string name() const override { return "kit.example"; }
  void declare(oi::Declarations& d) override {
    d.describe("Kit example", "Writes 42: an example", "Writes 42: the plugin kit's example.", "Writes kit_example/value.");
    value_ = d.provide<oi::out::kit_example::Value>("Always 42.");
  }
  void process(oi::ViewContext& v) override { v.write(value_, oi::Status::Good).value = 42; }

 private:
  oi::Out<oi::out::kit_example::Value> value_;
};

}  // namespace

void register_stage() {
  oi::StageRegistry::instance().add(
      {"kit.example", "Writes 42: the plugin kit's example.", [] { return std::make_unique<ExampleStage>(); }});
}

}  // namespace kit_example
