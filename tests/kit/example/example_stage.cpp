// The example plugin's first step: writes a number, 42 unless its setting says another, as its own output
// kit_example/value, for every eye. Registered with its family and its method, it is the component
// kit_example.value.constant: the program puts the plugin's name first.
#include "example.hpp"

#include <memory>

#include "kit_example/outputs.hpp"  // its own outputs, made by the kit from outputs/
#include "openiris/pipeline.hpp"

namespace kit_example {
namespace {

class ConstantStep : public oi::Stage {
 public:
  void declare(oi::Declarations& d) override {
    d.describe("Kit example", "Writes a number: an example", "Writes the same number for every frame, 42 unless changed.",
               "Writes kit_example/value: the setting `value`, for every eye.");
    // Its setting is at the step's address, d.prefix(): "pipeline." and the step's ID, then the setting's own name.
    number_ = oi::Param<double>{d.settings().declare_double(d.prefix() + "value", 42.0, 0.0, 1000.0, "",
                                                             "The number it writes.")};
    value_ = d.provide<oi::out::kit_example::Value>("The setting `value`.");
  }
  void process(oi::ViewContext& v) override {
    v.write(value_, oi::Status::Good).value = v.settings.get(number_);
  }

 private:
  oi::Param<double> number_;
  oi::Out<oi::out::kit_example::Value> value_;
};

}  // namespace

void register_constant_step() {
  oi::StageRegistry::instance().add(
      {"value", "constant", "Writes a number: the SDK's example.", [] { return std::make_unique<ConstantStep>(); }});
}

}  // namespace kit_example
