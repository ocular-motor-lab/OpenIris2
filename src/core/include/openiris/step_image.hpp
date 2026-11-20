// Images steps give each other (PLUGINS-SPEC 3.2): an output of kind "image" that a step makes
// every frame, such as torsion.iris's iris pattern. Never in the sample: each view keeps room for
// the images its steps give, reused frame after frame, so nothing is copied or allocated once
// warmed up. What still holds a frame's image (a procedure that collected that frame) keeps it,
// and the view takes another from its pool for the next frame.
#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "openiris/measures.hpp"  // Status
#include "openiris/output_types.hpp"

namespace oi {

/// One image a step gave on one frame: `width` × `height` numbers, row by row, NaN where nothing
/// was seen. What they mean is its definition's (docs/outputs).
struct StepImage {
  int width = 0;
  int height = 0;
  /// What the definition says it holds besides the numbers (the iris pattern: 1 when sampled in the
  /// eye's own frame through the eye model, 0 in the image's).
  int flags = 0;
  /// Good when the step made it this frame; otherwise there's nothing to read.
  Status status = Status::NotMeasured;
  std::vector<float> pixels;
  /// Its size, keeping its room (no allocation once it has been this large).
  void resize(int w, int h) {
    width = w;
    height = h;
    pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  }
};

/// Buffers handed out again once whatever held them lets go (on any thread): a view takes a new
/// one only when the last is still held, so the pool grows only as far as what's held at once.
class StepImagePool {
 public:
  StepImagePool();
  [[nodiscard]] std::shared_ptr<StepImage> take();

 private:
  struct Free {
    std::mutex mutex;
    std::vector<std::unique_ptr<StepImage>> images;
  };
  std::shared_ptr<Free> free_;
};

/// A view's images this frame, as its steps give them: one buffer per image, by its definition.
class StepImages {
 public:
  /// A new frame: nothing given yet.
  void begin_frame();
  /// This frame's buffer for `def`: last frame's, unless something still holds it (then a fresh one
  /// from the pool), its status NotMeasured until the step says otherwise.
  StepImage& write(const OutputDef* def);
  /// The image of `def` a step gave this frame, as given, to read or to hold; nullptr when none did.
  [[nodiscard]] std::shared_ptr<const StepImage> get(const OutputDef* def) const;

 private:
  struct Slot {
    const OutputDef* def = nullptr;
    std::shared_ptr<StepImage> image;
    bool written = false;
  };
  std::vector<Slot> slots_;
  StepImagePool pool_;
};

}  // namespace oi
