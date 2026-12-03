// The example plugin's second step, which runs a model: reads the pupil's center, gives its x to a network through
// ONNX Runtime and writes what the network says as its own output, kit_example/value/doubled. The network is
// models/kit_example/double.onnx, which makes y = x + x: a real one is trained anywhere (in Python, say) and exported to ONNX.
#include "example.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>

#include <onnxruntime_cxx_api.h>  // from the kit's OpenIris2::onnxruntime

#include "kit_example/outputs.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/model_files.hpp"
#include "openiris/outputs.hpp"
#include "openiris/pipeline.hpp"

namespace kit_example {
namespace {

namespace fs = std::filesystem;

class ModelStep : public oi::Stage {
 public:
  void declare(oi::Declarations& d) override {
    d.describe("Kit example, model", "A model doubles the pupil's x: an example",
               "Gives the pupil's horizontal position to a tiny network that doubles it, and writes the result.",
               "Reads oi/pupil/center, runs models/kit_example/double.onnx with ONNX Runtime and writes kit_example/value/doubled.");
    model_file_ = oi::Param<std::string>{d.settings().declare_file(
        d.prefix() + "model_file", "", {"onnx"}, "The network's file (empty: kit_example/double.onnx, in a models folder).",
        oi::Live::Idle)};
    center_ = d.require<oi::out::PupilCenter>("The pupil's center: its x goes through the network.");
    doubled_ = d.provide<oi::out::kit_example::ValueDoubled>("The network's answer for the pupil's x.");
  }

  void process(oi::ViewContext& v) override {
    const auto center = v.get(center_);
    if (!center.good()) {
      // Nothing to give the network (a blink, no pupil): the answer isn't measured either, and says why.
      v.write(doubled_, center ? center.status() : oi::Status::NotMeasured);
      return;
    }
    if (!session_) load(v.settings);  // when the first frame needs it, not when the profile is read
    float x = static_cast<float>(center->center.x);
    const std::int64_t shape[1] = {1};
    Ort::Value input = Ort::Value::CreateTensor<float>(memory_, &x, 1, shape, 1);
    const char* input_names[] = {input_name_.c_str()};
    const char* output_names[] = {output_name_.c_str()};
    auto answer = session_->Run(Ort::RunOptions{nullptr}, input_names, &input, 1, output_names, 1);
    v.write(doubled_, oi::Status::Good).value = answer[0].GetTensorData<float>()[0];
  }

 private:
  void load(const oi::SettingsSnapshot& settings) {
    std::string file = settings.get(model_file_);
    if (file.empty()) {
      // The one lookup for models: the program's models folder, then the models folder of each plugins folder,
      // so an installed plugin brings its models.
      for (const auto& folder : oi::model_folders()) {
        const fs::path candidate = folder / "kit_example" / "double.onnx";
        if (fs::exists(candidate)) {
          file = candidate.string();
          break;
        }
      }
    }
    if (file.empty() || !fs::exists(file)) {
      throw std::runtime_error("the example's network (kit_example/double.onnx) is not in any models folder: set OPENIRIS_MODELS, "
                               "or the step's model_file");
    }
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "kit_example");  // one per process
    Ort::SessionOptions options;
    options.SetIntraOpNumThreads(1);
    session_ = std::make_unique<Ort::Session>(env, fs::path(file).native().c_str(), options);
    Ort::AllocatorWithDefaultOptions allocator;
    input_name_ = session_->GetInputNameAllocated(0, allocator).get();
    output_name_ = session_->GetOutputNameAllocated(0, allocator).get();
    // Recordings and calibration records list the model files a run used.
    const std::string sha = oi::sha256_file(fs::path(file));
    oi::note_model_file({id(), "double", "", sha, file, std::string("ONNX Runtime ") + OrtGetApiBase()->GetVersionString() + ", CPU, 1 thread"});
  }

  oi::Param<std::string> model_file_;
  oi::In<oi::out::PupilCenter> center_;
  oi::Out<oi::out::kit_example::ValueDoubled> doubled_;
  std::unique_ptr<Ort::Session> session_;
  Ort::MemoryInfo memory_ = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
  std::string input_name_, output_name_;
};

}  // namespace

void register_model_step() {
  oi::StageRegistry::instance().add(
      {"value", "model", "A model doubles the pupil's x: the SDK's example.", [] { return std::make_unique<ModelStep>(); }});
}

}  // namespace kit_example
