#include "openiris/version.hpp"
#include "openiris/remote.hpp"

#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <deque>
#include <mutex>
#include <set>
#include <thread>

#include <asio.hpp>
#include <zstd.h>

#include "openiris/clock.hpp"
#include "openiris/commands.hpp"
#include "openiris/recording.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/settings.hpp"
#include "openiris/tracker.hpp"

namespace oi {

namespace {

using asio::ip::tcp;
using asio::ip::udp;

// A listening port that's ours alone. On Windows SO_REUSEADDR lets a second program bind a port that's
// already listening (two OpenIris on one port, neither told), so it's SO_EXCLUSIVEADDRUSE there; elsewhere
// SO_REUSEADDR only lets a restarted server take its port back from connections still closing.
void claim_port(tcp::acceptor& acceptor) {
#if defined(_WIN32)
  acceptor.set_option(asio::detail::socket_option::boolean<SOL_SOCKET, SO_EXCLUSIVEADDRUSE>(true));
#else
  acceptor.set_option(tcp::acceptor::reuse_address(true));
#endif
}

// JSON-RPC 2.0 error codes.
constexpr int kParseError = -32700;
constexpr int kInvalidRequest = -32600;
constexpr int kMethodNotFound = -32601;
constexpr int kCommandError = -32000;

constexpr std::size_t kMaxLine = 1 << 20;     // a request longer than 1 MB is refused
constexpr std::size_t kMaxQueued = 20000;     // messages waiting for a slow client before it's dropped
constexpr double kMaxImageRate = 15.0;        // Hz: images are for seeing, not for measuring
constexpr int kImageLevel = 1;                // zstd's fastest; with the row differences, about 2:1 on eye images
constexpr double kImageWait = 0.5;            // s: frames held longer than this for their sample are given up
constexpr int kProtocolVersion = 1;  // remote.hello: goes up when a change would break existing clients
#if defined(_WIN32)
constexpr const char* kSystem = "windows";
#elif defined(__APPLE__)
constexpr const char* kSystem = "macos";
#else
constexpr const char* kSystem = "linux";
#endif
constexpr auto kSettingsMerge = std::chrono::milliseconds(5);  // settings changes this close go out as one
constexpr auto kChangesMerge = std::chrono::milliseconds(20);  // change notices this close go out as one
constexpr double kMaxStatusRate = 30.0;  // Hz

Json number(double v) { return std::isnan(v) ? Json(nullptr) : Json(v); }

Json error_reply(const Json& id, int code, const std::string& message) {
  return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", code}, {"message", message}}}};
}


}  // namespace

/// What a client asked of the eye images (remote.subscribe {"images": ...}).
struct ImageOptions {
  bool on = false;
  double rate = 5.0;  ///< Hz, at most kMaxImageRate
  std::array<bool, kEyeCount> eyes{true, true};
  int step = 1;       ///< every step-th pixel, in x and y
  bool compress = true;  ///< "delta-zstd": each row as differences from the pixel on its left, then zstd; else "raw"
  std::vector<std::pair<int, int>> cameras;  ///< Whole frames (ENGINE-SPEC 5.8): camera, step.
  bool full_sample = false;  ///< The frame's sample in full (ENGINE-SPEC 5.9), not chosen columns.

  /// `images`: true, false, or {"rate", "eyes", "step", "format"} (on; what it leaves out stays).
  void update(const Json& images) {
    if (images.is_boolean()) {
      on = images.get<bool>();
      return;
    }
    if (!images.is_object()) throw CommandError("images must be true, false or {\"rate\", \"eyes\", \"step\", \"format\"}");
    ImageOptions o = *this;
    o.on = images.value("enabled", true);
    if (images.contains("rate")) {
      if (!images["rate"].is_number()) throw CommandError("images.rate must be a number (Hz)");
      o.rate = images["rate"].get<double>();
      if (!(o.rate > 0) || o.rate > kMaxImageRate) throw CommandError("images.rate must be more than 0 and at most 15 Hz");
    }
    if (images.contains("eyes")) {
      const Json& e = images["eyes"];
      if (!e.is_array()) throw CommandError("images.eyes must be a list: [\"left\", \"right\"]");
      o.eyes = {false, false};
      for (const auto& name : e) {
        if (name == "left") o.eyes[0] = true;
        else if (name == "right") o.eyes[1] = true;
        else throw CommandError("images.eyes must be a list: [\"left\", \"right\"]");
      }
    }
    if (images.contains("step")) {
      if (!images["step"].is_number_integer()) throw CommandError("images.step must be a whole number from 1 to 16");
      o.step = images["step"].get<int>();
      if (o.step < 1 || o.step > 16) throw CommandError("images.step must be a whole number from 1 to 16");
    }
    if (images.contains("cameras")) {
      const Json& cs = images["cameras"];
      const char* how = "images.cameras must be a list of cameras: [0, 1] or [{\"camera\": 0, \"step\": 4}]";
      if (!cs.is_array()) throw CommandError(how);
      o.cameras.clear();
      for (const auto& c : cs) {
        const Json cam_json = c.is_object() ? c.value("camera", Json()) : c;
        const Json step_json = c.is_object() ? c.value("step", Json(o.step)) : Json(o.step);
        if (!cam_json.is_number_integer() || !step_json.is_number_integer()) throw CommandError(how);
        const int cam = cam_json.get<int>(), st = step_json.get<int>();
        if (cam < 0 || cam >= kMaxCameras || st < 1 || st > 16) throw CommandError(how);
        o.cameras.emplace_back(cam, st);
      }
    }
    if (images.contains("sample")) {
      const std::string f = images["sample"].is_string() ? images["sample"].get<std::string>() : "";
      if (f != "full" && f != "columns") throw CommandError("images.sample must be \"columns\" or \"full\"");
      o.full_sample = f == "full";
    }
    if (images.contains("format")) {
      const std::string f = images["format"].is_string() ? images["format"].get<std::string>() : "";
      if (f != "delta-zstd" && f != "raw") throw CommandError("images.format must be \"delta-zstd\" or \"raw\"");
      o.compress = f == "delta-zstd";
    }
    *this = o;
  }

  [[nodiscard]] Json to_json() const {
    if (!on) return false;
    Json e = Json::array();
    for (Eye eye : kEyes) {
      if (eyes[static_cast<std::size_t>(index(eye))]) e.push_back(to_string(eye));
    }
    Json c = Json::array();
    for (const auto& [camera, s] : cameras) c.push_back({{"camera", camera}, {"step", s}});
    return {{"rate", rate},
            {"eyes", e},
            {"step", step},
            {"format", compress ? "delta-zstd" : "raw"},
            {"cameras", c},
            {"sample", full_sample ? "full" : "columns"}};
  }
};

/// The output IDs a stream asks for: a list of strings, or `absent` when not given.
std::vector<std::string> outputs_param(const Json& params, const std::vector<std::string>& absent) {
  if (!params.contains("outputs")) return absent;
  const Json& o = params["outputs"];
  if (!o.is_array()) throw CommandError("outputs must be a list of output IDs (\"oi/gaze/*\")");
  std::vector<std::string> out;
  for (const auto& id : o) {
    if (!id.is_string()) throw CommandError("outputs must be a list of output IDs (\"oi/gaze/*\")");
    out.push_back(id.get<std::string>());
  }
  return out;
}

class RemoteServer::Impl {
 public:
  Impl(Tracker& tracker, RemoteConfig config)
      : tracker_(tracker), acceptor_(io_), udp_socket_(io_) {
    const auto address = asio::ip::make_address(config.bind);
    const tcp::endpoint endpoint(address, config.port);
    acceptor_.open(endpoint.protocol());
    claim_port(acceptor_);
    acceptor_.bind(endpoint);
    acceptor_.listen();
    port_ = acceptor_.local_endpoint().port();
    udp_socket_.open(udp::v4());
    udp_socket_.non_blocking(true);  // the live thread never waits on the network

    event_listener_ = tracker_.on_event([this](const Event& e) { on_event(e); });
    sample_listener_ = tracker_.on_sample([this](const SampleRef& s) { on_sample(s); });
    settings_listener_ = tracker_.settings().on_change([this](const SettingsChange& c) { on_settings(c); });
    change_listener_ = tracker_.on_change([this](const std::vector<std::string>& topics) { on_changed(topics); });

    accept();
    thread_ = std::thread([this] {
      configure_current_thread("oi-remote", ThreadPriority::Normal);
      io_.run();
    });
  }

  ~Impl() {
    // After these return, the tracker never calls into this object again.
    tracker_.remove_change_listener(change_listener_);
    tracker_.settings().remove_change_listener(settings_listener_);
    tracker_.remove_sample_listener(sample_listener_);
    tracker_.remove_event_listener(event_listener_);
    io_.stop();
    if (thread_.joinable()) thread_.join();
    // The io thread is gone: close everything from here.
    asio::error_code ec;
    acceptor_.close(ec);
    settings_timer_.cancel();
    changes_timer_.cancel();
    for (auto& s : sessions_) {
      end_edits(*s);
      s->close();
    }
    sessions_.clear();
    pending_frames_.clear();
    ZSTD_freeCCtx(cctx_);
  }

  [[nodiscard]] std::uint16_t port() const { return port_; }
  [[nodiscard]] std::size_t clients() const { return client_count_.load(); }

 private:
  class Session : public std::enable_shared_from_this<Session> {
   public:
    Session(Impl& server, tcp::socket socket, int id)
        : id(id), server_(server), socket_(std::move(socket)), image_timer_(socket_.get_executor()),
          status_timer_(socket_.get_executor()) {
      asio::error_code ec;
      socket_.set_option(tcp::no_delay(true), ec);  // replies and notifications go out at once
    }

    void start() { read(); }

    void close() {
      ++image_generation_;
      image_timer_.cancel();
      ++status_generation_;
      status_timer_.cancel();
      asio::error_code ec;
      socket_.shutdown(tcp::socket::shutdown_both, ec);
      socket_.close(ec);
    }

    void send(const Json& message) { send_text(message.dump()); }
    /// Queues a line. `image`: it carries images, counted until written (images_queued()).
    void send_text(std::string line, bool image = false) {
      if (queue_.size() >= kMaxQueued) {
        // The client doesn't keep up: drop it rather than let memory grow without bound.
        close();
        return;
      }
      line += '\n';
      queue_.push_back({std::move(line), image});
      if (image) ++images_queued_;
      if (queue_.size() == 1) write();
    }

    /// The sample as one flat JSON object, with the outputs this client asked for.
    const std::string& sample_json(const SampleBlock& s, Tracker& tracker) {
      if (table_layout != s.layout_ptr()) {
        table.emplace(s.layout(), outputs, tracker.settings().to_json());
        table_layout = s.layout_ptr();
      }
      table->json(s, scratch);
      return scratch;
    }

    /// A sample notification, with the outputs this client asked for.
    void send_sample(const SampleBlock& s, Tracker& tracker) {
      send_text(R"({"jsonrpc":"2.0","method":"sample","params":)" + sample_json(s, tracker) + "}");
    }

    /// Starts (or stops) the image timer, after `images` changed: the first image is due at once,
    /// then one every 1/rate s.
    void restart_images() {
      ++image_generation_;
      image_timer_.cancel();
      image_due = false;
      if (!images.on) return;
      next_image_ = std::chrono::steady_clock::now();
      wait_for_image();
    }

    /// Starts (or stops) the status timer, after status_rate changed: one at once, then one every
    /// 1/rate s.
    void restart_status() {
      ++status_generation_;
      status_timer_.cancel();
      if (status_rate <= 0) return;
      server_.send_status(*this);
      wait_for_status();
    }

    /// Images queued and not yet written to the socket.
    [[nodiscard]] int images_queued() const { return images_queued_; }

    const int id;             // the connection, as settings notifications name it
    bool interface = false;   // remote.hello {"role": "interface"}: its setting changes are the interface's
    bool settings = false;    // settings notifications
    bool changes = false;     // change notices (ENGINE-SPEC 5.2)
    double status_rate = 0;   // status notifications per second (0: none)
    std::set<std::string> editing;  // settings.begin_edit without end_edit: ended if it goes away
    bool events = false;
    bool samples = false;
    int decimate = 1;
    std::uint64_t seen = 0;
    std::vector<std::string> outputs = default_stream_outputs();
    std::optional<SampleTable> table;  // the columns sent, for the samples' layout
    SampleLayoutPtr table_layout;
    std::string scratch;
    ImageOptions images;
    bool image_due = false;  // the timer says it's time for an image: the next frame set's goes out

   private:
    void read() {
      auto self = shared_from_this();
      asio::async_read_until(socket_, asio::dynamic_buffer(buffer_, kMaxLine), '\n',
                             [this, self](const asio::error_code& ec, std::size_t n) {
                               if (ec) {
                                 if (ec == asio::error::not_found) {
                                   send(error_reply(nullptr, kInvalidRequest, "request too long"));
                                 }
                                 server_.remove(self);
                                 return;
                               }
                               std::string line = buffer_.substr(0, n);
                               buffer_.erase(0, n);
                               while (!line.empty() && (line.back() == '\n' || line.back() == '\r')) line.pop_back();
                               if (!line.empty()) server_.handle(*this, line);
                               read();
                             });
    }

    void write() {
      auto self = shared_from_this();
      asio::async_write(socket_, asio::buffer(queue_.front().text), [this, self](const asio::error_code& ec, std::size_t) {
        if (ec) {
          server_.remove(self);
          return;
        }
        if (queue_.front().image) --images_queued_;
        queue_.pop_front();
        if (!queue_.empty()) write();
      });
    }

    void wait_for_status() {
      auto self = shared_from_this();
      status_timer_.expires_after(std::chrono::duration_cast<std::chrono::steady_clock::duration>(
          std::chrono::duration<double>(1.0 / status_rate)));
      status_timer_.async_wait([this, self, generation = status_generation_](const asio::error_code& ec) {
        if (ec || generation != status_generation_ || status_rate <= 0) return;
        server_.send_status(*this);
        wait_for_status();
      });
    }

    void wait_for_image() {
      auto self = shared_from_this();
      image_timer_.expires_at(next_image_);
      image_timer_.async_wait([this, self, generation = image_generation_](const asio::error_code& ec) {
        if (ec || generation != image_generation_ || !images.on) return;  // cancelled or replaced
        image_due = true;
        const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>(1.0 / images.rate));
        next_image_ += interval;
        const auto now = std::chrono::steady_clock::now();
        if (next_image_ < now) next_image_ = now + interval;  // fell behind: don't catch up in a burst
        wait_for_image();
        server_.want_images();
      });
    }

    struct Line {
      std::string text;
      bool image = false;
    };

    Impl& server_;
    tcp::socket socket_;
    asio::steady_timer image_timer_;
    asio::steady_timer status_timer_;
    std::uint64_t status_generation_ = 0;
    std::chrono::steady_clock::time_point next_image_;
    std::uint64_t image_generation_ = 0;  // a timer started before the last restart or close is stale
    int images_queued_ = 0;
    std::string buffer_;
    std::deque<Line> queue_;
  };

  void accept() {
    acceptor_.async_accept([this](const asio::error_code& ec, tcp::socket socket) {
      if (ec) return;  // closed
      auto session = std::make_shared<Session>(*this, std::move(socket), next_session_id_++);
      sessions_.insert(session);
      client_count_.store(sessions_.size());
      session->start();
      accept();
    });
  }

  void remove(const std::shared_ptr<Session>& s) {
    end_edits(*s);
    s->close();
    sessions_.erase(s);
    client_count_.store(sessions_.size());
    update_sample_subscribers();
    update_settings_subscribers();
    update_change_subscribers();
    forget_images_if_unwanted();
  }

  // ---- Images (remote.subscribe {"images": ...}) ----
  //
  // Each subscribed client has a timer, on this thread, that marks it due. Then the newest frames
  // are taken (shared references: nothing is copied on the tracker's threads) and held until the
  // live path publishes their sample, so the region, the frame and the sample sent together are
  // the same frame's. While waiting, the live listener posts samples here; otherwise it doesn't.

  /// A client is due an image.
  void want_images() {
    // Frames already waiting for their sample (the live path is behind, as offline) are kept:
    // newer ones would only wait longer.
    if (!pending_frames_.empty() && now() - pending_since_ < kImageWait) return;
    pending_frames_ = tracker_.latest_frames();
    pending_since_ = now();
    if (pending_frames_.empty() || !pending_frames_[0]) {
      pending_frames_.clear();  // not tracking: the next tick looks again
      return;
    }
    images_waiting_.store(!offer_images(tracker_.latest_sample()), std::memory_order_relaxed);
  }

  /// Sends the pending frames to the clients due one if `sample` is theirs. True when done (sent,
  /// or nothing left to send); false to wait for the next sample.
  bool offer_images(const SampleRef& sample) {
    if (pending_frames_.empty()) return true;
    if (!sample) return false;
    const std::uint64_t pending = pending_frames_[0]->info().frame_number;
    if (sample->info.frame_number != pending) {
      // Older: the live path hasn't got to the frames yet; wait (unless the numbers went back, as
      // after a seek). Newer: it skipped them; take the newest frames and try again.
      if (sample->info.frame_number < pending && now() - pending_since_ < kImageWait) return false;
      pending_frames_ = tracker_.latest_frames();
      pending_since_ = now();
      if (pending_frames_.empty() || !pending_frames_[0]) {
        pending_frames_.clear();
        return true;
      }
      if (sample->info.frame_number != pending_frames_[0]->info().frame_number) return false;
    }
    send_images(*sample);
    pending_frames_.clear();  // let the frames go back to the pool
    return true;
  }

  /// One "images" notification per due client: its eyes, and the sample of the same frame.
  void send_images(const SampleBlock& sample) {
    struct Encoded {
      Eye eye;
      int step;
      bool compress;
      std::optional<std::string> json;
    };
    std::vector<Encoded> done;  // each eye encoded once per step and format, whoever asks
    auto encoded = [&](Eye eye, const ImageOptions& o) -> const std::optional<std::string>& {
      for (const auto& e : done) {
        if (e.eye == eye && e.step == o.step && e.compress == o.compress) return e.json;
      }
      done.push_back({eye, o.step, o.compress, encode_eye(sample, eye, o)});
      return done.back().json;
    };
    struct EncodedFrame {
      int camera, step;
      bool compress;
      std::optional<std::string> json;
    };
    std::vector<EncodedFrame> frames;  // each whole frame encoded once per step and format
    auto encoded_frame = [&](int camera, int step, bool compress) -> const std::optional<std::string>& {
      for (const auto& f : frames) {
        if (f.camera == camera && f.step == step && f.compress == compress) return f.json;
      }
      frames.push_back({camera, step, compress, encode_frame(camera, step, compress)});
      return frames.back().json;
    };
    std::optional<std::string> full;  // the sample in full, made once if anyone wants it
    char head[160];
    std::snprintf(head, sizeof head, R"({"jsonrpc":"2.0","method":"images","params":{"frame_number":%llu,"eyes":[)",
                  static_cast<unsigned long long>(sample.info.frame_number));
    for (const auto& session : sessions_) {
      if (!session->image_due) continue;
      session->image_due = false;
      if (session->images_queued() > 0) continue;  // the last one isn't written yet: skip this one
      std::string message = head;
      bool first = true;
      for (Eye eye : kEyes) {
        if (!session->images.eyes[static_cast<std::size_t>(index(eye))]) continue;
        const auto& json = encoded(eye, session->images);
        if (!json) continue;
        if (!first) message += ',';
        message += *json;
        first = false;
      }
      message += ']';
      if (!session->images.cameras.empty()) {
        message += R"(,"frames":[)";
        bool first_frame = true;
        for (const auto& [camera, step] : session->images.cameras) {
          const auto& json = encoded_frame(camera, step, session->images.compress);
          if (!json) continue;
          if (!first_frame) message += ',';
          message += *json;
          first_frame = false;
        }
        message += ']';
      }
      message += R"(,"sample":)";
      if (session->images.full_sample) {
        if (!full) full = full_sample_json(sample, layout_generation(sample.layout_ptr())).dump();
        message += *full;
      } else {
        message += session->sample_json(sample, tracker_);
      }
      message += "}}";
      session->send_text(std::move(message), true);
    }
  }

  /// An eye's image, as JSON: where it is on the camera, then its pixels. Empty when the eye has
  /// no view, or its view had no frame.
  std::optional<std::string> encode_eye(const SampleBlock& sample, Eye eye, const ImageOptions& o) {
    const int v = sample.layout().view_of(eye);
    if (v < 0) return std::nullopt;
    const ViewInfo& info = sample.info.views[static_cast<std::size_t>(v)];
    if (!info.tracked || info.camera < 0 || info.camera >= static_cast<int>(pending_frames_.size())) return std::nullopt;
    const FrameRef& ref = pending_frames_[static_cast<std::size_t>(info.camera)];
    if (!ref || ref->info().frame_number != info.frame_number) return std::nullopt;
    const Frame& f = *ref;
    // The view's region (full-sensor pixels), within what the camera sent.
    const Rect& roi = f.info().roi;
    Rect r = info.region.empty() ? roi : info.region;
    const int x0 = std::max(r.x, roi.x), y0 = std::max(r.y, roi.y);
    const int x1 = std::min(r.x + r.width, roi.x + roi.width), y1 = std::min(r.y + r.height, roi.y + roi.height);
    r = x1 > x0 && y1 > y0 ? Rect{x0, y0, x1 - x0, y1 - y0} : roi;
    Json meta = {{"eye", to_string(eye)},
                 {"camera", info.camera},
                 {"frame_number", info.frame_number},
                 {"hw_timestamp", number(info.hw_timestamp)},
                 {"resampled", info.corners.set},
                 {"corners", info.corners.set ? Json(info.corners.xy) : Json(nullptr)}};
    return encode_pixels(f, r, o.step, o.compress, std::move(meta));
  }

  /// A camera's whole frame (the region it sent), as JSON: where it is on the sensor, then its
  /// pixels. Empty when the camera had no frame.
  std::optional<std::string> encode_frame(int camera, int step, bool compress) {
    if (camera < 0 || camera >= static_cast<int>(pending_frames_.size())) return std::nullopt;
    const FrameRef& ref = pending_frames_[static_cast<std::size_t>(camera)];
    if (!ref) return std::nullopt;
    const Frame& f = *ref;
    Json meta = {{"camera", camera}, {"frame_number", f.info().frame_number}, {"hw_timestamp", number(f.info().hw_timestamp)}};
    return encode_pixels(f, f.info().roi, step, compress, std::move(meta));
  }

  /// A region of a frame (full-sensor pixels, within what the camera sent): `meta`, then where it
  /// is, its size and its pixels, every step-th in x and y, "delta-zstd" or "raw".
  std::string encode_pixels(const Frame& f, const Rect& r, int step, bool want_compress, Json meta) {
    const Rect& roi = f.info().roi;
    const int columns = (r.width + step - 1) / step;
    const int rows = (r.height + step - 1) / step;
    const std::size_t n = static_cast<std::size_t>(columns) * static_cast<std::size_t>(rows);
    pixels_.resize(n);
    for (int j = 0; j < rows; ++j) {
      const std::uint8_t* src = f.row(r.y - roi.y + j * step) + (r.x - roi.x);
      std::uint8_t* dst = pixels_.data() + static_cast<std::size_t>(j) * static_cast<std::size_t>(columns);
      if (step == 1) {
        std::memcpy(dst, src, static_cast<std::size_t>(columns));
      } else {
        for (int i = 0; i < columns; ++i) dst[i] = src[i * step];
      }
    }
    const std::uint8_t* data = pixels_.data();
    std::size_t size = n;
    bool compress = want_compress;
    if (compress) {
      // Neighbors are alike: their differences (mod 256) compress half again better than the
      // pixels (the "Sub" filter of PNG). Then zstd.
      deltas_.resize(n);
      for (int j = 0; j < rows; ++j) {
        const std::size_t row = static_cast<std::size_t>(j) * static_cast<std::size_t>(columns);
        deltas_[row] = pixels_[row];
        for (std::size_t i = 1; i < static_cast<std::size_t>(columns); ++i) {
          deltas_[row + i] = static_cast<std::uint8_t>(pixels_[row + i] - pixels_[row + i - 1]);
        }
      }
      compressed_.resize(ZSTD_compressBound(n));
      const std::size_t z = ZSTD_compressCCtx(cctx_, compressed_.data(), compressed_.size(), deltas_.data(), n, kImageLevel);
      if (ZSTD_isError(z)) {
        compress = false;  // can't happen with a big enough buffer; send it raw rather than nothing
      } else {
        data = compressed_.data();
        size = z;
      }
    }
    meta["x"] = r.x;
    meta["y"] = r.y;
    meta["width"] = r.width;
    meta["height"] = r.height;
    meta["step"] = step;
    meta["columns"] = columns;
    meta["rows"] = rows;
    meta["format"] = compress ? "delta-zstd" : "raw";
    meta["bytes"] = size;
    std::string out = meta.dump();
    out.pop_back();  // the closing brace: the pixels follow
    out += R"(,"data":")";
    append_base64(out, data, size);
    out += "\"}";
    return out;
  }

  /// The generation of a samples' layout (samples.layout), remembered for the last layout.
  const std::string& layout_generation(const SampleLayoutPtr& layout) {
    if (layout != generation_layout_) {
      generation_ = describe_layout(*layout).value("generation", std::string());
      generation_layout_ = layout;
    }
    return generation_;
  }

  /// No client wants images any more: let the frames held for them go.
  void forget_images_if_unwanted() {
    for (const auto& s : sessions_) {
      if (s->images.on) return;
    }
    pending_frames_.clear();
    images_waiting_.store(false, std::memory_order_relaxed);
  }

  void update_change_subscribers() {
    int n = 0;
    for (const auto& s : sessions_) n += s->changes ? 1 : 0;
    change_subscribers_.store(n);
  }

  // Any thread: part of what an interface shows changed. Merged for a moment, then one notice.
  void on_changed(const std::vector<std::string>& topics) {
    if (change_subscribers_.load(std::memory_order_relaxed) == 0) return;
    asio::post(io_, [this, topics] {
      pending_topics_.insert(topics.begin(), topics.end());
      if (changes_pending_) return;
      changes_pending_ = true;
      changes_timer_.expires_after(kChangesMerge);
      changes_timer_.async_wait([this](const asio::error_code& ec) {
        if (ec) return;
        changes_pending_ = false;
        const Json n = {{"jsonrpc", "2.0"}, {"method", "changed"}, {"params", {{"topics", pending_topics_}}}};
        pending_topics_.clear();
        for (const auto& s : sessions_) {
          if (s->changes) s->send(n);
        }
      });
    });
  }

  // The io thread: the engine's status to one client (the "status" command: the engine's, with the
  // clients connected).
  void send_status(Session& s) {
    Json status;
    try {
      status = tracker_.commands().invoke("status");
    } catch (const std::exception&) {
      return;
    }
    s.send({{"jsonrpc", "2.0"}, {"method", "status"}, {"params", std::move(status)}});
  }

  void update_settings_subscribers() {
    int n = 0;
    for (const auto& s : sessions_) n += s->settings ? 1 : 0;
    settings_subscribers_.store(n);
  }

  /// Ends the edits a client started and didn't end (it went away mid-drag).
  void end_edits(Session& s) {
    for (const auto& path : s.editing) tracker_.settings().end_edit(path);
    s.editing.clear();
  }

  // Any thread: a settings change. Who made it: the command running on this thread, if any.
  void on_settings(const SettingsChange& c) {
    if (settings_subscribers_.load(std::memory_order_relaxed) == 0 || c.values.empty()) return;
    Json values = Json::object();
    for (const auto& [path, v] : c.values) values[path] = Settings::value_to_json(v);
    asio::post(io_, [this, version = c.version, origin = c.origin, client = CommandRegistry::caller().client,
                     values = std::move(values)] {
      // A change by someone else goes out after the ones waiting, not merged with them.
      if (settings_pending_ && (origin != pending_origin_ || client != pending_client_)) send_settings();
      pending_values_.update(values);
      pending_version_ = std::max(pending_version_, version);
      pending_origin_ = origin;
      pending_client_ = client;
      if (!settings_pending_) {
        settings_pending_ = true;
        settings_timer_.expires_after(kSettingsMerge);
        settings_timer_.async_wait([this](const asio::error_code& ec) {
          if (!ec && settings_pending_) send_settings();
        });
      }
    });
  }

  // The io thread: the settings notification for the changes waiting.
  void send_settings() {
    settings_pending_ = false;
    settings_timer_.cancel();
    const auto snap = tracker_.settings().snapshot();
    const Json n = {{"jsonrpc", "2.0"},
                    {"method", "settings"},
                    {"params",
                     {{"version", pending_version_},
                      {"schema", snap->schema()},
                      {"origin", to_string(pending_origin_)},
                      {"client", pending_client_},
                      {"values", pending_values_},
                      {"editing", tracker_.settings().editing()}}}};
    pending_values_ = Json::object();
    for (const auto& s : sessions_) {
      if (s->settings) s->send(n);
    }
  }

  void update_sample_subscribers() {
    int n = 0;
    for (const auto& s : sessions_) n += s->samples ? 1 : 0;
    sample_subscribers_.store(n);
  }

  // Runs on the io thread.
  void handle(Session& session, const std::string& line) {
    Json request = Json::parse(line, nullptr, false);
    if (request.is_discarded()) {
      session.send(error_reply(nullptr, kParseError, "not valid JSON"));
      return;
    }
    if (!request.is_object() || request.value("jsonrpc", "") != "2.0" || !request.contains("method") ||
        !request["method"].is_string()) {
      session.send(error_reply(request.is_object() ? request.value("id", Json(nullptr)) : Json(nullptr), kInvalidRequest,
                               "expected a JSON-RPC 2.0 request object"));
      return;
    }
    const bool notification = !request.contains("id");
    const Json id = request.value("id", Json(nullptr));
    const std::string method = request["method"];
    const Json params = request.value("params", Json::object());

    Json reply;
    try {
      Json result;
      if (method == "remote.subscribe") {
        ImageOptions images = session.images;
        if (params.contains("images")) images.update(params["images"]);  // checked before anything changes
        session.outputs = outputs_param(params, session.outputs);
        session.events = params.value("events", session.events);
        session.settings = params.value("settings", session.settings);
        session.changes = params.value("changes", session.changes);
        const double status_rate = params.value("status", session.status_rate);
        if (!(status_rate >= 0 && status_rate <= kMaxStatusRate)) {
          throw CommandError("status must be a rate from 0 (off) to 30 per second");
        }
        session.samples = params.value("samples", session.samples);
        session.decimate = std::max(1, params.value("decimate", session.decimate));
        session.table.reset();
        session.table_layout.reset();
        update_sample_subscribers();
        update_settings_subscribers();
        update_change_subscribers();
        if (params.contains("status") && status_rate != session.status_rate) {
          session.status_rate = status_rate;
          session.restart_status();
        }
        if (params.contains("images")) {
          session.images = images;
          session.restart_images();
          forget_images_if_unwanted();
        }
        result = {{"events", session.events},
                  {"samples", session.samples},
                  {"decimate", session.decimate},
                  {"outputs", session.outputs},
                  {"images", session.images.to_json()},
                  {"settings", session.settings},
                  {"changes", session.changes},
                  {"status", session.status_rate}};
      } else if (method == "remote.hello") {
        // Who's connecting (ENGINE-SPEC 5.3). An interface's setting changes count as the
        // interface's, as the app's own are; other programs' as remote changes.
        session.interface = params.value("role", std::string()) == "interface";
        asio::error_code ec;
        const std::string host = asio::ip::host_name(ec);
        result = {{"protocol", kProtocolVersion},
                  {"openiris", build_id()},
                  {"host", host},
                  {"system", kSystem},
                  {"now", now()},
                  {"client", session.id},
                  {"role", session.interface ? "interface" : "program"}};
      } else if (method == "remote.udp") {
        result = configure_udp(params);
      } else if (method == "remote.commands") {
        result = Json::array();
        for (const auto& c : tracker_.commands().list()) {
          if (c.local_only) continue;  // playback and reprocessing (SPEC 16.6)
          result.push_back({{"name", c.name}, {"help", c.help}, {"allowed", c.allowed.describe()}, {"query", c.query}});
        }
      } else {
        const Caller caller{session.interface ? ChangeOrigin::Ui : ChangeOrigin::Remote, session.id};
        result = tracker_.commands().invoke(method, params, caller);
        // Edits it starts and doesn't end are ended when it goes away.
        if (method == "settings.begin_edit") session.editing.insert(params.value("path", std::string()));
        if (method == "settings.end_edit") session.editing.erase(params.value("path", std::string()));
      }
      reply = {{"jsonrpc", "2.0"}, {"id", id}, {"result", result}};
    } catch (const CommandError& e) {
      const std::string what = e.what();
      reply = error_reply(id, what.rfind("unknown command", 0) == 0 ? kMethodNotFound : kCommandError, what);
    } catch (const std::exception& e) {
      reply = error_reply(id, kCommandError, e.what());
    }
    if (!notification) session.send(reply);
  }

  Json configure_udp(const Json& params) {
    std::lock_guard lock(udp_mutex_);
    if (!params.value("enabled", true)) {
      udp_enabled_ = false;
      return {{"enabled", false}};
    }
    const std::string host = params.value("host", std::string("127.0.0.1"));
    const auto port = params.at("port").get<std::uint16_t>();
    // The stream is the server's, not a connection's: each call sets it up whole, so what an
    // earlier client asked for doesn't carry over (unlike remote.subscribe, per connection).
    udp_outputs_ = outputs_param(params, default_stream_outputs());
    udp_table_.reset();
    udp_layout_.reset();
    udp_target_ = udp::endpoint(asio::ip::make_address(host), port);
    udp_enabled_ = true;
    return {{"enabled", true}, {"host", host}, {"port", port}, {"outputs", udp_outputs_}};
  }

  // Any thread.
  void on_event(const Event& e) {
    Json n = {{"jsonrpc", "2.0"}, {"method", "event"}, {"params", event_json(e)}};
    const bool state = e.source == "state";
    asio::post(io_, [this, n = std::move(n), state] {
      for (const auto& s : sessions_) {
        if (s->events) s->send(n);
        if (state && s->status_rate > 0) send_status(*s);  // a state change: the status at once
      }
    });
  }

  // The live thread: keep it short. The datagram is written into a reused buffer: no allocation
  // once the stream's table is built (at the first sample of a run, when the layout is new).
  void on_sample(const SampleRef& ref) {
    {
      std::unique_lock lock(udp_mutex_, std::try_to_lock);  // never wait on a reconfiguration
      if (lock.owns_lock() && udp_enabled_) {
        if (udp_layout_ != ref->layout_ptr()) {
          udp_table_.emplace(ref->layout(), udp_outputs_, tracker_.settings().to_json());
          udp_layout_ = ref->layout_ptr();
        }
        udp_table_->json(*ref, udp_buffer_);
        asio::error_code ec;
        udp_socket_.send_to(asio::buffer(udp_buffer_), udp_target_, 0, ec);  // non-blocking; a full buffer drops
      }
    }
    const bool samples = sample_subscribers_.load(std::memory_order_relaxed) > 0;
    const bool images = images_waiting_.load(std::memory_order_relaxed);  // frames wait for this sample
    if (samples || images) {
      // The sample itself goes to the io thread (shared), which writes each client's JSON.
      asio::post(io_, [this, ref, samples, images] {
        if (samples) {
          for (const auto& session : sessions_) {
            if (session->samples && (session->seen++ % static_cast<std::uint64_t>(session->decimate)) == 0) {
              session->send_sample(*ref, tracker_);
            }
          }
        }
        if (images && offer_images(ref)) images_waiting_.store(false, std::memory_order_relaxed);
      });
    }
  }

  Tracker& tracker_;
  asio::io_context io_;
  tcp::acceptor acceptor_;
  udp::socket udp_socket_;
  std::mutex udp_mutex_;
  udp::endpoint udp_target_;
  bool udp_enabled_ = false;
  std::vector<std::string> udp_outputs_ = default_stream_outputs();
  std::optional<SampleTable> udp_table_;
  SampleLayoutPtr udp_layout_;
  std::string udp_buffer_;
  std::set<std::shared_ptr<Session>> sessions_;
  std::atomic<std::size_t> client_count_{0};
  std::atomic<int> sample_subscribers_{0};
  // Images, on the io thread: the frames held for clients due one, until their sample comes.
  std::vector<FrameRef> pending_frames_;
  double pending_since_ = 0;
  std::atomic<bool> images_waiting_{false};  // read by the live listener
  ZSTD_CCtx* cctx_ = ZSTD_createCCtx();
  std::vector<std::uint8_t> pixels_;
  std::vector<std::uint8_t> deltas_;
  std::vector<std::uint8_t> compressed_;
  SampleLayoutPtr generation_layout_;  // full samples: the layout whose generation is below
  std::string generation_;
  std::uint16_t port_ = 0;
  int event_listener_ = 0;
  int sample_listener_ = 0;
  int settings_listener_ = 0;
  int change_listener_ = 0;
  // Change notices (remote.subscribe {"changes": true}), on the io thread.
  std::atomic<int> change_subscribers_{0};
  asio::steady_timer changes_timer_{io_};
  bool changes_pending_ = false;
  std::set<std::string> pending_topics_;
  int next_session_id_ = 1;
  // Settings notifications (remote.subscribe {"settings": true}), on the io thread: changes that
  // come close together go out as one (a profile loading sets many).
  std::atomic<int> settings_subscribers_{0};
  asio::steady_timer settings_timer_{io_};
  bool settings_pending_ = false;
  Json pending_values_ = Json::object();
  std::uint64_t pending_version_ = 0;
  ChangeOrigin pending_origin_ = ChangeOrigin::Code;
  int pending_client_ = 0;
  std::thread thread_;
};

// ---------------------------------------------------------------------------------------------
// The legacy adapter
// ---------------------------------------------------------------------------------------------

Json legacy_data_json(const SampleBlock* s) {
  auto eye = [&](Eye e) -> Json {
    const int view = s ? s->layout().view_of(e) : -1;
    if (!s || view < 0 || !s->info.views[static_cast<std::size_t>(view)].tracked) {
      return {{"FrameNumber", nullptr}, {"Seconds", nullptr}, {"Pupil", nullptr}, {"CRs", Json::array()}};
    }
    const ViewInfo& info = s->info.views[static_cast<std::size_t>(view)];
    Json crs = Json::array();
    if (const auto g = s->read<out::Glints>(view)) {
      for (int k = 0; k < g->glints.count; ++k) {
        const auto& p = g->glints.items[static_cast<std::size_t>(k)].position;
        crs.push_back({{"X", number(p.x)}, {"Y", number(p.y)}});
      }
    }
    const auto c = s->read<out::PupilCenter>(view);
    const auto z = s->read<out::PupilSize>(view);
    const double x = c ? c->center.x : kNaN, y = c ? c->center.y : kNaN, d = z ? z->diameter : kNaN;
    return {{"FrameNumber", info.frame_number},
            {"Seconds", number(info.hw_timestamp)},
            {"Pupil", {{"Center", {{"X", number(x)}, {"Y", number(y)}}}, {"Size", {{"Width", number(d)}, {"Height", number(d)}}}, {"Angle", 0.0}}},
            {"CRs", crs}};
  };
  return {{"Left", eye(Eye::Left)}, {"Right", eye(Eye::Right)}, {"Extra", nullptr}};
}

class LegacyServer::Impl {
 public:
  Impl(Tracker& tracker, LegacyConfig config) : tracker_(tracker), acceptor_(io_), udp_(io_) {
    const auto address = asio::ip::make_address(config.bind);
    const tcp::endpoint te(address, config.tcp_port);
    acceptor_.open(te.protocol());
    claim_port(acceptor_);
    acceptor_.bind(te);
    acceptor_.listen();
    udp_.open(udp::v4());
    udp_.bind(udp::endpoint(address, config.udp_port));
    listener_ = tracker_.on_sample([this](const SampleRef& s) {
      std::lock_guard lock(waiters_mutex_);
      if (waiters_.empty()) return;
      std::vector<std::function<void(const SampleBlock&)>> w;
      w.swap(waiters_);
      asio::post(io_, [w = std::move(w), s] {
        for (auto& f : w) f(*s);
      });
    });
    accept();
    receive_udp();
    thread_ = std::thread([this] {
      configure_current_thread("oi-legacy", ThreadPriority::Normal);
      io_.run();
    });
  }

  ~Impl() {
    tracker_.remove_sample_listener(listener_);
    io_.stop();
    if (thread_.joinable()) thread_.join();
    asio::error_code ec;
    acceptor_.close(ec);
    udp_.close(ec);
  }

  [[nodiscard]] std::uint16_t tcp_port() const { return acceptor_.local_endpoint().port(); }
  [[nodiscard]] std::uint16_t udp_port() const { return udp_.local_endpoint().port(); }

 private:
  using Reply = std::function<void(const std::string&)>;

  // Runs one command; calls reply (maybe later, for WAITFORDATA) unless the command has no reply.
  void execute(const std::string& line, const Reply& reply) {
    std::string text = line;
    while (!text.empty() && (text.back() == '\r' || text.back() == '\n')) text.pop_back();
    const auto bar = text.find('|');
    std::string command = text.substr(0, bar);
    const std::string data = bar == std::string::npos ? std::string() : text.substr(bar + 1);
    for (char& c : command) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    auto run = [&](const std::string& name, const Json& params = Json::object()) {
      try {
        return tracker_.commands().invoke(name, params);
      } catch (const std::exception&) {
        return Json();  // like OpenIris: refused commands are ignored
      }
    };
    if (command == "STARTRECORDING") {
      run("recording.start");
    } else if (command == "STOPRECORDING") {
      run("recording.stop");
    } else if (command == "SETSESSIONNAME") {
      run("settings.set", {{"path", "recording.session_name"}, {"value", data}});
    } else if (command == "RECORDEVENT") {
      run("event.add", {{"message", data}, {"source", "remote"}});
      const SampleRef s = tracker_.latest_sample();
      reply(std::to_string(s ? s->info.frame_number : 0));
    } else if (command == "GETDATA") {
      const SampleRef s = tracker_.latest_sample();
      reply(legacy_data_json(s.get()).dump());
    } else if (command == "WAITFORDATA") {
      std::lock_guard lock(waiters_mutex_);
      waiters_.push_back([reply](const SampleBlock& s) { reply(legacy_data_json(&s).dump()); });
    } else if (command == "CALIBRATION") {
      reply("ack");
    } else if (command == "TESEMPTY") {
      reply("D");
    }
  }

  struct Connection : std::enable_shared_from_this<Connection> {
    explicit Connection(Impl& s, tcp::socket sock) : server(s), socket(std::move(sock)) {}
    Impl& server;
    tcp::socket socket;
    std::string buffer;
    std::deque<std::string> out;
    void read() {
      auto self = shared_from_this();
      asio::async_read_until(socket, asio::dynamic_buffer(buffer, kMaxLine), '\n',
                             [this, self](const asio::error_code& ec, std::size_t n) {
                               if (ec) return;
                               const std::string line = buffer.substr(0, n);
                               buffer.erase(0, n);
                               std::weak_ptr<Connection> weak = self;
                               server.execute(line, [weak](const std::string& r) {
                                 if (auto c = weak.lock()) c->send(r);
                               });
                               read();
                             });
    }
    void send(const std::string& r) {
      out.push_back(r);
      if (out.size() == 1) write();
    }
    void write() {
      auto self = shared_from_this();
      asio::async_write(socket, asio::buffer(out.front()), [this, self](const asio::error_code& ec, std::size_t) {
        if (ec) return;
        out.pop_front();
        if (!out.empty()) write();
      });
    }
  };

  void accept() {
    acceptor_.async_accept([this](const asio::error_code& ec, tcp::socket socket) {
      if (ec) return;
      asio::error_code e2;
      socket.set_option(tcp::no_delay(true), e2);
      auto c = std::make_shared<Connection>(*this, std::move(socket));
      c->read();
      accept();
    });
  }

  void receive_udp() {
    udp_.async_receive_from(asio::buffer(udp_buffer_), udp_from_, [this](const asio::error_code& ec, std::size_t n) {
      if (ec) {
        if (ec == asio::error::operation_aborted) return;
        receive_udp();
        return;
      }
      const udp::endpoint to = udp_from_;
      execute(std::string(udp_buffer_.data(), n), [this, to](const std::string& r) {
        auto data = std::make_shared<std::string>(r);
        udp_.async_send_to(asio::buffer(*data), to, [data](const asio::error_code&, std::size_t) {});
      });
      receive_udp();
    });
  }

  Tracker& tracker_;
  asio::io_context io_;
  tcp::acceptor acceptor_;
  udp::socket udp_;
  std::array<char, 65536> udp_buffer_{};
  udp::endpoint udp_from_;
  std::mutex waiters_mutex_;
  std::vector<std::function<void(const SampleBlock&)>> waiters_;
  int listener_ = 0;
  std::thread thread_;
};

LegacyServer::LegacyServer(Tracker& tracker, LegacyConfig config)
    : impl_(std::make_unique<Impl>(tracker, std::move(config))) {}
LegacyServer::~LegacyServer() = default;
std::uint16_t LegacyServer::tcp_port() const { return impl_->tcp_port(); }
std::uint16_t LegacyServer::udp_port() const { return impl_->udp_port(); }

void declare_remote_settings(Settings& settings) {
  settings.declare_bool("remote.shm", true,
                        "Publish samples in shared memory (openiris2_samples) for programs on this computer.", Live::Idle);
  settings.declare_bool("remote.legacy", true,
                        "Accept OpenIris's text protocol (STARTRECORDING, GETDATAâ€¦) on TCP 9002 and UDP 9003, so "
                        "existing scripts keep working. Same address as remote.bind.",
                        Live::Idle);
  settings.declare_bool("remote.enabled", true, "Accept remote control (JSON-RPC over TCP).", Live::Idle);
  settings.declare_text("remote.bind", "127.0.0.1",
                        "Address to listen on. 127.0.0.1: this computer only. 0.0.0.0: every network interface "
                        "(anyone who can connect controls the tracker).",
                        Live::Idle);
  {
    ParamDesc port;  // a port's number names it: typed (UI-SPEC 13.3)
    port.path = "remote.port";
    port.type = ParamType::Int;
    port.default_value = std::int64_t{9010};
    port.min = 1;
    port.max = 65535;
    port.help = "TCP port for remote control.";
    port.live = Live::Idle;
    port.typed = true;
    settings.declare(std::move(port));
  }
}

RemoteConfig remote_config(const Settings& settings, bool* enabled) {
  const auto snap = settings.snapshot();
  RemoteConfig c;
  c.bind = std::get<std::string>(snap->value(settings.index_of("remote.bind")));
  c.port = static_cast<std::uint16_t>(std::get<std::int64_t>(snap->value(settings.index_of("remote.port"))));
  if (enabled) *enabled = std::get<bool>(snap->value(settings.index_of("remote.enabled")));
  return c;
}

LegacyConfig legacy_config(const Settings& settings, bool* enabled) {
  const auto snap = settings.snapshot();
  LegacyConfig c;
  c.bind = std::get<std::string>(snap->value(settings.index_of("remote.bind")));
  if (enabled) *enabled = std::get<bool>(snap->value(settings.index_of("remote.legacy")));
  return c;
}

RemoteServer::RemoteServer(Tracker& tracker, RemoteConfig config)
    : impl_(std::make_unique<Impl>(tracker, std::move(config))) {}
RemoteServer::~RemoteServer() = default;
std::uint16_t RemoteServer::port() const { return impl_->port(); }
std::size_t RemoteServer::clients() const { return impl_->clients(); }

}  // namespace oi
