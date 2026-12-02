// Debug images (PLUGINS-SPEC 10): pictures a step makes of its own workings, for people. Made only
// while debug mode is on (the system setting debug.enabled) and an interface on this computer is
// looking at one, so they cost nothing otherwise: when nobody looks, a step's request for its buffer
// is one atomic read. Never in the sample, a recording, a stream or the remote API: the local
// client hands the newest to the interface, a remote one has none.
#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace oi {

/// The system setting that turns debug mode on (bool, this computer's: profiles neither keep nor
/// reset it).
inline constexpr const char* kDebugMode = "debug.enabled";

/// A debug image a step declares (Declarations::debug_image): data the components' catalog carries, so
/// an interface lists it with no code of its own about the step.
struct DebugImageDef {
  std::string id;     ///< "gray": one of the step's own
  std::string title;  ///< "The iris now, gray"
  std::string help;   ///< What it shows, for people.
  /// The values drawn black and white, gray in between; NaN is drawn as not seen.
  float black = 0.0f;
  float white = 1.0f;
  /// Drawn instead from the image's own darkest to its brightest (the 1 % beyond each clipped):
  /// for faint structure, such as an iris's gray levels.
  bool stretch = false;
};

/// A debug image a step made on one frame: `width` × `height` numbers, row by row, NaN where nothing
/// was seen.
struct DebugImage {
  int width = 0;
  int height = 0;
  std::vector<float> pixels;
  /// How tall a row is drawn, in columns' widths: 1, square pixels; more, a row taller than a
  /// column is wide (the iris unwrapped in its true proportions).
  float row_height = 1.0f;
  /// The camera's frame it was made on (set by the core).
  std::uint64_t frame_number = 0;
  /// Counts the images made in its place: a newer one has a larger number, a paused frame's again
  /// too (set by the core).
  std::uint64_t serial = 0;
  /// Set by the step once it filled the image: only a made one is shown.
  bool made = false;
  /// Its size, keeping its room (no allocation once it has been this large).
  void resize(int w, int h) {
    width = w;
    height = h;
    pixels.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
  }
};

/// What a step's declare() gets for each debug image it declares: which of its own it is.
class DebugImageOut {
 public:
  DebugImageOut() = default;
  explicit DebugImageOut(int index) : index_(index) {}
  [[nodiscard]] int index() const { return index_; }

 private:
  int index_ = -1;
};

/// Every view's steps' debug images while a profile runs: made by the steps on the live thread,
/// looked at by the interface. Asking for the newest (look) is what says an image is looked at; a
/// step gets a buffer to fill (take) only for an image looked at within kLookedWithin, and the
/// core publishes it once the step ran. Slots are added before any frame and never after.
class DebugImages {
 public:
  /// An image looked at this recently is made; one not looked at for longer stops being made.
  static constexpr double kLookedWithin = 1.0;  // s
  using Clock = double (*)();
  /// `clock`: the engine's (oi::now), or a test's.
  explicit DebugImages(Clock clock);
  DebugImages(const DebugImages&) = delete;
  DebugImages& operator=(const DebugImages&) = delete;

  /// Before any frame: a slot for step `step`'s image `def` on view `view`; its index.
  int add(int view, std::string step, DebugImageDef def);
  [[nodiscard]] int size() const { return static_cast<int>(slots_.size()); }

  // The live thread (each view's on one thread at a time):
  /// The buffer to fill for `slot` this frame (not made yet, its size and room kept), or nullptr
  /// when nobody looked at it within kLookedWithin: then one atomic read, no clock.
  DebugImage* take(int slot);
  /// Once the step ran: the buffer taken this frame, if the step made it, becomes the newest.
  void publish(int slot, std::uint64_t frame_number);

  // The interface:
  /// The newest made of step `step`'s image `id` on view `view` (nullptr when none yet), and from
  /// now on it's looked at, for kLookedWithin.
  std::shared_ptr<const DebugImage> look(int view, const std::string& step, const std::string& id);
  /// Nothing is looked at any more (debug mode turned off): no step makes one from the next frame.
  void forget();

 private:
  struct Slot {
    int view = 0;
    std::string step;
    DebugImageDef def;
    std::atomic<double> asked;  // when last looked at (the clock's), or -inf
    // The live thread's alone: this frame's buffer, and whether it was taken.
    std::shared_ptr<DebugImage> writing;
    bool taken = false;
    std::uint64_t made = 0;
    std::mutex mutex;  // guards `newest`
    std::shared_ptr<DebugImage> newest;
  };
  Clock clock_;
  std::vector<std::unique_ptr<Slot>> slots_;
};

}  // namespace oi
