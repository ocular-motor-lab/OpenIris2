// OpenIris 2: the user interface (spec 18). Dear ImGui + ImPlot, in the same process as the core.
//
// Every action goes through the command registry, so everything done here can later be done
// remotely. The UI redraws at the display's rate and never blocks the live path: it reads the
// latest frames and samples the engine publishes.
//
// Layout: a top bar with the main actions (start, record), a sidebar with tabs (setup, settings,
// tools), the cameras and traces in the middle, and a status bar along the bottom. The look
// (colors, fonts, icon buttons) is in ui_kit.cpp.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <implot.h>

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F  // OpenGL 1.2; missing from Windows' gl.h
#endif

#include "openiris/clock.hpp"
#include "openiris/latency.hpp"
#include "openiris/remote.hpp"
#include "openiris/shm.hpp"
#include "openiris/tracker.hpp"
#include "openiris/video_source.hpp"
#include "ui_kit.hpp"

namespace fs = std::filesystem;
using ui::Icon;
using ui::Tone;
namespace col = ui::color;

namespace {

// ---- Camera textures ----

struct CameraTexture {
  GLuint id = 0;
  int width = 0;
  int height = 0;
  std::uint64_t frame_number = ~0ull;
  std::int64_t position = -2;
  std::vector<std::uint8_t> rgba;

  void update(const oi::Frame& f) {
    if (f.info().frame_number == frame_number && f.info().source_position == position && id) return;
    frame_number = f.info().frame_number;
    position = f.info().source_position;
    if (!id) {
      glGenTextures(1, &id);
      glBindTexture(GL_TEXTURE_2D, id);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    // Gray to RGBA on the CPU: portable to every OpenGL version.
    rgba.resize(static_cast<std::size_t>(f.width()) * static_cast<std::size_t>(f.height()) * 4);
    for (int y = 0; y < f.height(); ++y) {
      const std::uint8_t* src = f.row(y);
      std::uint8_t* dst = rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(f.width()) * 4;
      for (int x = 0; x < f.width(); ++x) {
        dst[4 * x] = dst[4 * x + 1] = dst[4 * x + 2] = src[x];
        dst[4 * x + 3] = 255;
      }
    }
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (f.width() != width || f.height() != height) {
      width = f.width();
      height = f.height();
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    }
  }
};

// ---- Helpers ----

/// "min_area" → "Min area".
std::string humanize(std::string s) {
  for (char& c : s) {
    if (c == '_' || c == '.') c = ' ';
  }
  if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

/// Where a setting appears: its section's title and order, and the prefix the label drops.
struct Section {
  const char* prefix;
  const char* title;
  const char* description;
};
const Section kSections[] = {
    {"pipeline.pupil_approx.", "Pupil · first pass", "A quick, coarse search that tells the main pass where to look."},
    {"pipeline.pupil.", "Pupil", "The pupil's center and radial shape."},
    {"pipeline.glints.", "Glints", "Corneal reflections of the lights."},
    {"pipeline.", "Pipeline", ""},
    {"analysis.saccades.", "Saccades", "Live saccade detection from eye velocity."},
    {"analysis.blinks.", "Blinks", "Live blink detection from lost pupils."},
    {"analysis.", "Analysis", ""},
    {"eyes.", "Eyes", "Which camera and region shows each eye."},
    {"source.synthetic.", "Synthetic eyes", "The simulated cameras."},
    {"source.samples.", "Sample videos", "Recorded eyes played as live cameras."},
    {"source.", "Source", ""},
    {"recording.", "Recording", "What a recording saves, and where."},
    {"engine.", "Engine", "Memory and timing of the processing threads."},
    {"profiles.", "Profiles", "Where your own profiles are saved."},
    {"remote.", "Remote control", "Network and shared-memory access. Changes apply after restarting."},
    {"", "Other", ""},
};

const Section& section_of(const std::string& path) {
  for (const auto& s : kSections) {
    if (path.rfind(s.prefix, 0) == 0) return s;
  }
  return kSections[std::size(kSections) - 1];
}

std::string format_duration(double seconds) {
  const int s = static_cast<int>(seconds);
  char buf[32];
  if (s >= 3600) {
    std::snprintf(buf, sizeof buf, "%d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
  } else {
    std::snprintf(buf, sizeof buf, "%02d:%02d", s / 60, s % 60);
  }
  return buf;
}

bool is_video_file(const fs::path& p) {
  std::string ext = p.extension().string();
  for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return ext == ".mp4" || ext == ".avi" || ext == ".mov" || ext == ".mkv" || ext == ".m4v";
}

// ---- The app ----

enum class SourceKind { Synthetic, Samples, Video, Recording, Webcam };

class App {
 public:
  App() {
    // Video files: default to the sample videos, wherever they are.
    const auto samples = oi::find_sample_videos();
    if (samples.size() == 2) {
      std::snprintf(video_left_, sizeof video_left_, "%s", samples[0].c_str());
      std::snprintf(video_right_, sizeof video_right_, "%s", samples[1].c_str());
    }
    have_samples_ = samples.size() == 2 && oi::video_files_supported();
    std::snprintf(session_, sizeof session_, "session");

    // Remote control (spec 14): localhost only unless the settings say otherwise.
    oi::declare_remote_settings(tracker_.settings());
    bool enabled = false;
    const auto config = oi::remote_config(tracker_.settings(), &enabled);
    if (enabled) {
      try {
        remote_ = std::make_unique<oi::RemoteServer>(tracker_, config);
        endpoints_.push_back({"JSON-RPC (TCP)", config.bind + ":" + std::to_string(remote_->port()), true});
      } catch (const std::exception& e) {
        endpoints_.push_back({"JSON-RPC (TCP)", std::string("unavailable: ") + e.what(), false});
      }
    } else {
      endpoints_.push_back({"JSON-RPC (TCP)", "off", false});
    }
    if (std::get<bool>(tracker_.settings().snapshot()->value(tracker_.settings().index_of("remote.shm")))) {
      try {
        shm_ = std::make_unique<oi::ShmWriter>(tracker_);
        endpoints_.push_back({"Shared memory", shm_->name(), true});
      } catch (const std::exception& e) {
        endpoints_.push_back({"Shared memory", std::string("unavailable: ") + e.what(), false});
      }
    }
    bool legacy = false;
    const auto legacy_cfg = oi::legacy_config(tracker_.settings(), &legacy);
    if (legacy) {
      try {
        legacy_ = std::make_unique<oi::LegacyServer>(tracker_, legacy_cfg);
        endpoints_.push_back({"OpenIris protocol",
                              "TCP " + std::to_string(legacy_->tcp_port()) + ", UDP " + std::to_string(legacy_->udp_port()),
                              true});
      } catch (const std::exception& e) {
        endpoints_.push_back({"OpenIris protocol", std::string("unavailable: ") + e.what(), false});
      }
    }
  }

  void draw() {
    stats_ = tracker_.stats();
    // A non-looping run (offline processing) ended: stop, which closes its session.
    if (stats_.finished && running()) {
      const std::string folder = stats_.recording_folder;
      run("tracking.stop");
      notify(folder.empty() ? "Finished: every frame processed." : "Finished. Session saved in " + folder);
      if (!folder.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", folder.c_str());
    }
    // Recording timer and the folder to play back afterwards.
    if (stats_.recording && !was_recording_) {
      recording_started_ = oi::now();
      last_recording_ = stats_.recording_folder;
    }
    if (!stats_.recording && was_recording_ && !last_recording_.empty()) {
      std::snprintf(recording_folder_, sizeof recording_folder_, "%s", last_recording_.c_str());
      notify("Recording saved in " + last_recording_);
    }
    was_recording_ = stats_.recording;

    if (stats_.source != last_source_) {
      last_source_ = stats_.source;
      source_choice_ = kind_of(stats_.source);
    }
    handle_shortcuts();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 origin = vp->WorkPos;
    const ImVec2 size = vp->WorkSize;
    const float top_h = 60.0f;
    const float status_h = 30.0f;
    const float side_w = std::clamp(size.x * 0.26f, 320.0f, 400.0f);
    const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    // Top bar.
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(ImVec2(size.x, top_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::Begin("##top", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    draw_top_bar(top_h);
    ImGui::End();
    ImGui::PopStyleVar(2);

    // Sidebar.
    ImGui::SetNextWindowPos(ImVec2(origin.x, origin.y + top_h));
    ImGui::SetNextWindowSize(ImVec2(side_w, size.y - top_h - status_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::Begin("##side", nullptr, fixed);
    draw_sidebar();
    ImGui::End();
    ImGui::PopStyleVar();

    // Main area: cameras, playback, traces.
    ImGui::SetNextWindowPos(ImVec2(origin.x + side_w, origin.y + top_h));
    ImGui::SetNextWindowSize(ImVec2(size.x - side_w, size.y - top_h - status_h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 14));
    ImGui::Begin("##main", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    draw_main();
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();

    // Status bar.
    ImGui::SetNextWindowPos(ImVec2(origin.x, origin.y + size.y - status_h));
    ImGui::SetNextWindowSize(ImVec2(size.x, status_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::Begin("##status", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    draw_status_bar(status_h);
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (show_details_) draw_details_window();
    draw_toasts(ImVec2(origin.x + size.x, origin.y + size.y - status_h));
  }

  /// Files or a folder dropped on the window.
  void on_drop(const std::vector<std::string>& paths) {
    std::vector<std::string> videos;
    for (const auto& p : paths) {
      std::error_code ec;
      if (fs::is_directory(p, ec)) {
        std::snprintf(recording_folder_, sizeof recording_folder_, "%s", p.c_str());
        source_choice_ = SourceKind::Recording;
        tab_request_ = 0;
        notify("Recording folder set. Press Use to play it, or Process to track it again.");
        return;
      }
      if (is_video_file(p)) videos.push_back(p);
    }
    if (videos.empty()) {
      notify("Drop video files (.mp4, .avi, .mov) or a recording folder.", true);
      return;
    }
    std::sort(videos.begin(), videos.end());
    std::snprintf(video_left_, sizeof video_left_, "%s", videos[0].c_str());
    std::snprintf(video_right_, sizeof video_right_, "%s", videos.size() > 1 ? videos[1].c_str() : "");
    source_choice_ = SourceKind::Video;
    tab_request_ = 0;
    notify(videos.size() > 1 ? "Video files set: left and right." : "Video file set (one camera).");
  }

  /// For --smoke: issue a command directly.
  void command(const std::string& name, const oi::Json& params = oi::Json::object()) { run(name, params); }
  void load_profile(const std::string& name) { load_profile_ui(name); }
  void select_tab(int tab) { tab_request_ = tab; }
  [[nodiscard]] std::string last_error() {
    std::lock_guard lock(error_mutex_);
    return error_;
  }
  [[nodiscard]] oi::Json status() const { return tracker_.stats_json(); }

  void shutdown() {
    if (worker_.joinable()) worker_.join();
    if (latency_thread_.joinable()) latency_thread_.join();
    shm_.reset();
    legacy_.reset();
    remote_.reset();
    tracker_.stop();
    for (auto& t : textures_) {
      if (t.id) glDeleteTextures(1, &t.id);
    }
  }

 private:
  struct Endpoint {
    std::string name;
    std::string address;
    bool ok;
  };
  struct Toast {
    std::string text;
    bool error;
    double time;
  };
  struct LatencyView {
    bool done = false;
    std::string error;
    double truth = 0;
    oi::LatencyResult r;
  };

  // ---- Commands and notices ----

  [[nodiscard]] bool running() const { return stats_.state == oi::State::Tracking || stats_.state == oi::State::Recording; }
  [[nodiscard]] bool idle() const { return stats_.state == oi::State::Idle || stats_.state == oi::State::Error; }

  bool run(const std::string& name, const oi::Json& params = oi::Json::object()) {
    try {
      tracker_.commands().invoke(name, params);
      std::lock_guard lock(error_mutex_);
      error_.clear();
      return true;
    } catch (const std::exception& e) {
      {
        std::lock_guard lock(error_mutex_);
        error_ = e.what();
      }
      notify(e.what(), true);
      return false;
    }
  }

  bool can(const std::string& command) { return tracker_.commands().available(command); }

  // Callable from background tasks too.
  void notify(const std::string& text, bool error = false) {
    std::lock_guard lock(toast_mutex_);
    if (!toasts_.empty() && toasts_.back().text == text) {
      toasts_.back().time = oi::now();
      return;
    }
    toasts_.push_back({text, error, oi::now()});
    if (toasts_.size() > 4) toasts_.erase(toasts_.begin());
  }

  void load_profile_ui(const std::string& name) {
    try {
      const auto problems = tracker_.load_profile(name);
      if (problems.empty()) {
        notify("Profile loaded: " + name);
      } else {
        notify("Profile loaded, but some settings didn't apply: " + problems[0], true);
      }
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
  }

  /// Runs slow work (decoding videos) off the UI thread, so the window stays responsive.
  void in_background(const std::string& what, std::function<void()> work) {
    if (busy_) return;
    if (worker_.joinable()) worker_.join();
    {
      std::lock_guard lock(busy_mutex_);
      busy_text_ = what;
    }
    busy_ = true;
    worker_ = std::thread([this, work = std::move(work)] {
      work();
      busy_ = false;
    });
  }

  [[nodiscard]] std::string busy_text() {
    std::lock_guard lock(busy_mutex_);
    return busy_text_;
  }

  static SourceKind kind_of(const std::string& name) {
    if (name == "samples") return SourceKind::Samples;
    if (name == "video") return SourceKind::Video;
    if (name == "recording") return SourceKind::Recording;
    if (name == "webcam") return SourceKind::Webcam;
    return SourceKind::Synthetic;
  }

  void toggle_tracking() {
    if (can("tracking.start") && !busy_) {
      run("tracking.start");
    } else if (can("tracking.stop")) {
      run("tracking.stop");
    }
  }

  void toggle_recording() {
    if (can("recording.start")) {
      run("recording.start", {{"name", std::string(session_)}});
    } else if (can("recording.stop")) {
      run("recording.stop");
    }
  }

  void handle_shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsAnyItemActive()) return;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
      if (stats_.seekable && running()) {
        run(stats_.paused ? "playback.play" : "playback.pause");
      } else {
        toggle_tracking();
      }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) toggle_tracking();
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) toggle_recording();
    if (stats_.seekable && running()) {
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) run("playback.step", {{"frames", -1}});
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) run("playback.step", {{"frames", 1}});
    }
  }

  // ---- Top bar ----

  void draw_top_bar(float h) {
    const float fh = ImGui::GetFrameHeight();
    const float big = 36.0f;
    // Title.
    ImGui::SetCursorPosY((h - 22.0f) * 0.5f);
    {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ui::draw_icon(ImGui::GetWindowDrawList(), Icon::Eye, ImVec2(p.x + 11, p.y + 11), 22, col::kAccent);
      ImGui::Dummy(ImVec2(22, 22));
    }
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - ImGui::GetFontSize() * 18.0f / 15.0f) * 0.5f);
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("OpenIris 2");
    ImGui::PopFont();

    // State.
    ImGui::SameLine(0, 18);
    ImGui::SetCursorPosY((h - fh) * 0.5f);
    const oi::State state = stats_.state;
    ImU32 dot = col::kTextFaint;
    const char* label = "Idle";
    bool pulsing = false;
    switch (state) {
      case oi::State::Idle: break;
      case oi::State::Starting: dot = col::kWarn; label = "Starting…"; break;
      case oi::State::Tracking: dot = col::kGood; label = stats_.paused ? "Paused" : "Tracking"; break;
      case oi::State::Recording: dot = col::kRecord; label = "Recording"; pulsing = true; break;
      case oi::State::Calibrating: dot = col::kAccent; label = "Calibrating"; break;
      case oi::State::Stopping: dot = col::kWarn; label = "Stopping…"; break;
      case oi::State::Error: dot = col::kBad; label = "Error"; break;
    }
    ui::pill(label, dot, pulsing);

    // Main actions, centered.
    const float actions_w = 130 + 10 + 150 + 10 + 190 + 90;
    const float center_x = std::max(ImGui::GetCursorPosX() + 24, (ImGui::GetWindowWidth() - actions_w) * 0.5f);
    ImGui::SameLine(center_x);
    ImGui::SetCursorPosY((h - big) * 0.5f);
    if (running() || state == oi::State::Stopping) {
      if (ui::icon_button("stop", Icon::Stop, "Stop", Tone::Neutral, can("tracking.stop"), big, 130)) run("tracking.stop");
      if (ImGui::IsItemHovered()) ui::tooltip("Stop tracking (Enter)");
    } else {
      if (ui::icon_button("start", Icon::Play, state == oi::State::Starting ? "Starting…" : "Start", Tone::Primary,
                          (can("tracking.start") && !busy_), big, 130)) {
        run("tracking.start");
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Start tracking with the current source and settings (Space or Enter)");
    }
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - big) * 0.5f);
    if (stats_.recording) {
      if (ui::icon_button("recstop", Icon::Stop, "Stop recording", Tone::Danger, can("recording.stop"), big, 150)) {
        run("recording.stop");
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Stop recording (R). Saved in\n%s", stats_.recording_folder.c_str());
    } else {
      if (ui::icon_button("rec", Icon::Record, "Record", Tone::Neutral, can("recording.start"), big, 150)) {
        run("recording.start", {{"name", std::string(session_)}});
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip(running() ? "Record a session (R)" : "Start tracking first, then record (R)");
      }
      // A red dot on the record icon, so it reads as "record" even when idle.
      const ImVec2 a = ImGui::GetItemRectMin();
      const ImVec2 b = ImGui::GetItemRectMax();
      if (can("recording.start")) {
        const float isz = std::round(big * 0.36f);
        const float content = isz + big * 0.25f + ImGui::CalcTextSize("Record").x;
        const float x = a.x + ((b.x - a.x) - content) * 0.5f + isz * 0.5f;
        ui::draw_icon(ImGui::GetWindowDrawList(), Icon::Record, ImVec2(x, (a.y + b.y) * 0.5f), isz, col::kRecord);
      }
    }
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - fh) * 0.5f);
    ImGui::SetNextItemWidth(190);
    ImGui::BeginDisabled(stats_.recording);
    ImGui::InputTextWithHint("##session", "session name", session_, sizeof session_);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Name of the next recording. The folder gets the date and time too.");
    }
    if (stats_.recording) {
      ImGui::SameLine(0, 12);
      ImGui::SetCursorPosY((h - ImGui::GetTextLineHeight()) * 0.5f);
      ImGui::PushFont(ui::fonts().mono);
      ImGui::PushStyleColor(ImGuiCol_Text, col::kRecord);
      ImGui::TextUnformatted(format_duration(oi::now() - recording_started_).c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }

    // Live numbers, right-aligned.
    char rate[32];
    char lat[32];
    std::snprintf(rate, sizeof rate, running() ? "%.0f Hz" : "–", stats_.live_rate);
    if (running() && stats_.latency.count > 0) {
      std::snprintf(lat, sizeof lat, "%.2f ms", stats_.latency.median * 1e3);
    } else {
      std::snprintf(lat, sizeof lat, "–");
    }
    const float col_w = 92;
    ImGui::SameLine(ImGui::GetWindowWidth() - 2 * col_w - 16);
    metric("Rate", rate, col_w, h, "Samples per second published by the live path.");
    ImGui::SameLine(0, 0);
    metric("Latency", lat, col_w, h, "Median time from a frame's arrival to its sample being published.");
  }

  void metric(const char* name, const char* value, float w, float h, const char* help) {
    ImGui::BeginGroup();
    const float total = ImGui::GetFontSize() * (13.0f + 18.0f) / 15.0f + 2;
    ImGui::SetCursorPosY((h - total) * 0.5f);
    ImGui::PushFont(ui::fonts().small);
    ImGui::PushStyleColor(ImGuiCol_Text, col::kTextDim);
    ImGui::TextUnformatted(name);
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 6);
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted(value);
    ImGui::PopFont();
    ImGui::EndGroup();
    if (ImGui::IsItemHovered()) ui::tooltip("%s", help);
    const float used = ImGui::GetItemRectSize().x;
    if (used < w) {
      ImGui::SameLine(0, 0);
      ImGui::Dummy(ImVec2(w - used, 1));
    }
  }

  // ---- Sidebar ----

  void draw_sidebar() {
    if (ImGui::BeginTabBar("##tabs", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
      const char* names[] = {"Setup", "Settings", "Tools"};
      for (int i = 0; i < 3; ++i) {
        const ImGuiTabItemFlags f = tab_request_ == i ? ImGuiTabItemFlags_SetSelected : 0;
        if (ImGui::BeginTabItem(names[i], nullptr, f)) {
          ImGui::Spacing();
          ImGui::BeginChild("##tabcontent", ImVec2(0, 0));
          if (i == 0) draw_setup_tab();
          if (i == 1) draw_settings_tab();
          if (i == 2) draw_tools_tab();
          ImGui::EndChild();
          ImGui::EndTabItem();
        }
      }
      tab_request_ = -1;
      ImGui::EndTabBar();
    }
  }

  void draw_setup_tab() {
    // Profile.
    ui::begin_card("profile");
    ui::card_title("Profile");
    ui::caption("A ready-made setup: source, pipeline and settings.");
    ImGui::Spacing();
    const auto list = tracker_.profiles();
    const std::string current = tracker_.current_profile();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::BeginDisabled(!idle() || busy_);
    if (ImGui::BeginCombo("##profiles", current.empty() ? "Choose a profile…" : current.c_str())) {
      bool any_user = false;
      for (int pass = 0; pass < 2; ++pass) {
        for (const auto& p : list) {
          if (p.built_in != (pass == 0)) continue;
          if (pass == 1 && !any_user) {
            ImGui::SeparatorText("Yours");
            any_user = true;
          }
          if (ImGui::Selectable(p.name.c_str(), p.name == current)) {
            in_background("Loading " + p.name + "…", [this, name = p.name] { load_profile_ui(name); });
          }
          if (ImGui::IsItemHovered() && !p.description.empty()) ui::tooltip("%s", p.description.c_str());
        }
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (!idle() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::tooltip("Stop tracking to change the profile.");
    for (const auto& p : list) {
      if (p.name == current && !p.description.empty()) ui::caption("%s", p.description.c_str());
    }
    ImGui::Spacing();
    if (ui::icon_button("saveprof", Icon::None, "Save current setup as…", Tone::Neutral)) {
      ImGui::OpenPopup("Save profile");
    }
    if (ImGui::BeginPopup("Save profile")) {
      ImGui::TextUnformatted("Profile name");
      ImGui::SetNextItemWidth(240);
      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
      const bool enter = ImGui::InputText("##pname", profile_name_, sizeof profile_name_, ImGuiInputTextFlags_EnterReturnsTrue);
      if (ui::icon_button("dosave", Icon::None, "Save", Tone::Primary, profile_name_[0] != 0) || (enter && profile_name_[0])) {
        if (run("profile.save", {{"name", std::string(profile_name_)}})) notify(std::string("Profile saved: ") + profile_name_);
        ImGui::CloseCurrentPopup();
      }
      ImGui::SameLine();
      if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    ui::end_card();
    ImGui::Spacing();

    // Source.
    ui::begin_card("source");
    ui::card_title("Source");
    ui::caption(idle() ? "Where the eye images come from." : "Stop tracking to change the source.");
    ImGui::Spacing();
    const SourceKind current_kind = kind_of(stats_.source);
    struct Option {
      SourceKind kind;
      const char* title;
      const char* description;
      bool available;
    };
    const bool videos = oi::video_files_supported();
    const Option options[] = {
        {SourceKind::Synthetic, "Synthetic eyes", "Simulated cameras with exact ground truth", true},
        {SourceKind::Samples, "Sample videos", have_samples_ ? "Real eyes, looping like live cameras" : "Not found on this computer", have_samples_},
        {SourceKind::Video, "Video files", videos ? "One file per camera; pause and seek" : "Needs a build with OpenCV", videos},
        {SourceKind::Recording, "Recorded session", "Play back or re-process a recording", true},
        {SourceKind::Webcam, "Webcam", videos ? "A camera on this computer (experimental)" : "Needs a build with OpenCV", videos},
    };
    for (const auto& o : options) {
      const bool active = o.kind == current_kind;
      if (ui::option_row(o.title, o.title, o.description, source_choice_ == o.kind, o.available && idle() && !busy_)) {
        source_choice_ = o.kind;
        // Sources that need nothing more switch at once.
        if (o.kind == SourceKind::Synthetic && !active) run("source.synthetic");
        if (o.kind == SourceKind::Samples && !active) {
          in_background("Loading the sample videos…", [this] {
            if (run("source.samples")) notify("Sample videos loaded. They loop until you stop.");
          });
        }
      }
      if (active) {
        // Mark the source in use.
        const ImVec2 b = ImGui::GetItemRectMax();
        const ImVec2 a = ImGui::GetItemRectMin();
        ImGui::PushFont(ui::fonts().small);
        const char* tag = "IN USE";
        const ImVec2 ts = ImGui::CalcTextSize(tag);
        ImGui::GetWindowDrawList()->AddText(ImVec2(b.x - ts.x - 10, a.y + 8), col::kAccent, tag);
        ImGui::PopFont();
      }
    }
    ImGui::Spacing();
    draw_source_details();
    ui::end_card();
  }

  void draw_source_details() {
    ImGui::BeginDisabled(!idle());
    switch (source_choice_) {
      case SourceKind::Synthetic:
      case SourceKind::Samples:
        break;
      case SourceKind::Video: {
        ImGui::TextUnformatted("Left eye");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##left", "path to a video file", video_left_, sizeof video_left_);
        ImGui::TextUnformatted("Right eye");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##right", "optional", video_right_, sizeof video_right_);
        ui::caption("Tip: drop video files on the window.");
        std::vector<std::string> files;
        if (video_left_[0]) files.emplace_back(video_left_);
        if (video_right_[0]) files.emplace_back(video_right_);
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ui::icon_button("usevid", Icon::Play, "Use", Tone::Primary, !files.empty(), 0, w)) {
          if (run("source.video", {{"files", files}})) notify("Video files loaded. Press Start.");
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Play the videos in a loop as the cameras. You can pause and seek.");
        ImGui::SameLine();
        if (ui::icon_button("procvid", Icon::StepForward, "Process", Tone::Neutral, !files.empty(), 0, w)) {
          if (run("processing.run", {{"files", files}, {"name", "processed"}})) notify("Processing every frame…");
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Track every frame from start to end, as fast as possible, into a new session.");
        break;
      }
      case SourceKind::Recording: {
        ImGui::TextUnformatted("Session folder");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##folder", "path to a recording folder", recording_folder_, sizeof recording_folder_);
        ui::caption("Tip: drop a folder on the window. The last recording is filled in for you.");
        const bool have = recording_folder_[0] != 0;
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ui::icon_button("userec", Icon::Play, "Use", Tone::Primary, have, 0, w)) {
          if (run("source.recording", {{"folder", std::string(recording_folder_)}})) notify("Recording loaded. Press Start.");
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Play the recording as the cameras. You can pause and seek.");
        ImGui::SameLine();
        if (ui::icon_button("procrec", Icon::StepForward, "Process", Tone::Neutral, have, 0, w)) {
          if (run("processing.run", {{"folder", std::string(recording_folder_)}, {"name", "processed"}})) {
            notify("Processing every frame…");
          }
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Track every frame again with the current settings, into a new session.");
        break;
      }
      case SourceKind::Webcam: {
        ImGui::SetNextItemWidth(120);
        ImGui::InputInt("Camera index", &webcam_index_);
        webcam_index_ = std::max(0, webcam_index_);
        if (ui::icon_button("usecam", Icon::Play, "Use", Tone::Primary, true, 0, ImGui::GetContentRegionAvail().x)) {
          if (run("source.webcam", {{"index", webcam_index_}})) notify("Webcam ready. Press Start.");
        }
        ui::caption("The operating system may ask for permission to use the camera.");
        break;
      }
    }
    ImGui::EndDisabled();
  }

  void draw_settings_tab() {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", "Search settings…", settings_filter_, sizeof settings_filter_);
    ImGui::Spacing();
    const auto descs = tracker_.settings().descriptors();
    const auto snap = tracker_.settings().snapshot();
    std::string filter = settings_filter_;
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    // Sections in their fixed order.
    std::map<int, std::vector<int>> by_section;
    for (int i = 0; i < static_cast<int>(descs.size()); ++i) {
      const auto& d = descs[static_cast<std::size_t>(i)];
      if (!filter.empty()) {
        std::string hay = d.path + " " + d.label + " " + d.help;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (hay.find(filter) == std::string::npos) continue;
      }
      const Section& s = section_of(d.path);
      by_section[static_cast<int>(&s - kSections)].push_back(i);
    }
    if (by_section.empty()) ui::caption("No setting matches \"%s\".", settings_filter_);
    for (const auto& [index, items] : by_section) {
      const Section& s = kSections[index];
      const bool open_default = std::string(s.prefix).rfind("pipeline", 0) == 0 || !filter.empty();
      ImGui::PushStyleColor(ImGuiCol_Header, col::kCard);
      ImGui::PushStyleColor(ImGuiCol_HeaderHovered, col::kFieldHover);
      ImGui::PushStyleColor(ImGuiCol_HeaderActive, col::kFieldActive);
      ImGui::PushFont(ui::fonts().body);
      const bool open = ImGui::CollapsingHeader(s.title, open_default ? ImGuiTreeNodeFlags_DefaultOpen : 0);
      ImGui::PopFont();
      ImGui::PopStyleColor(3);
      if (!open) continue;
      if (s.description[0]) ui::caption("%s", s.description);
      ImGui::PushID(s.title);
      if (ImGui::BeginTable("##rows", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        for (int i : items) {
          if (i >= snap->size()) continue;
          draw_setting(descs[static_cast<std::size_t>(i)], snap->value(i), s);
        }
        ImGui::EndTable();
      }
      ImGui::PopID();
      ImGui::Spacing();
    }
  }

  void draw_setting(const oi::ParamDesc& d, const oi::Value& v, const Section& section) {
    auto& settings = tracker_.settings();
    const bool locked = !d.dynamic && !idle();
    const bool modified = !(v == d.default_value);
    ImGui::PushID(d.path.c_str());
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    // Label: the path after the section prefix, readable. A dot marks changed values.
    std::string label = d.label.empty() || d.label == d.path ? d.path.substr(std::string(section.prefix).size()) : d.label;
    if (label.empty()) label = d.path;
    label = humanize(label);
    ImGui::AlignTextToFramePadding();
    if (modified) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      const float lh = ImGui::GetFrameHeight();
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x - 7, p.y + lh * 0.5f), 2.5f, col::kAccent);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, locked ? col::kTextFaint : col::kTextDim);
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) setting_tooltip(d, locked, modified);

    ImGui::TableNextColumn();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::BeginDisabled(locked);
    bool changed = false;
    oi::Value nv = v;
    char fmt[64];
    switch (d.type) {
      case oi::ParamType::Double: {
        double x = std::get<double>(v);
        const double span = d.max - d.min;
        const char* digits = span >= 100 ? "%.0f" : span >= 10 ? "%.1f" : "%.2f";
        std::snprintf(fmt, sizeof fmt, "%s%s%s", digits, d.units.empty() ? "" : " ", d.units.c_str());
        if (d.min < d.max) {
          changed = ImGui::SliderScalar("##v", ImGuiDataType_Double, &x, &d.min, &d.max, fmt);
        } else {
          changed = ImGui::InputDouble("##v", &x, 0, 0, fmt);
        }
        nv = x;
        break;
      }
      case oi::ParamType::Int: {
        int x = static_cast<int>(std::get<std::int64_t>(v));
        std::snprintf(fmt, sizeof fmt, "%%d%s%s", d.units.empty() ? "" : " ", d.units.c_str());
        if (d.min < d.max) {
          changed = ImGui::SliderInt("##v", &x, static_cast<int>(d.min), static_cast<int>(d.max), fmt);
        } else {
          changed = ImGui::InputInt("##v", &x);
        }
        nv = static_cast<std::int64_t>(x);
        break;
      }
      case oi::ParamType::Bool: {
        bool x = std::get<bool>(v);
        changed = ImGui::Checkbox("##v", &x);
        nv = x;
        break;
      }
      case oi::ParamType::Choice: {
        const std::string& cur = std::get<std::string>(v);
        if (ImGui::BeginCombo("##v", cur.c_str())) {
          for (const auto& c : d.choices) {
            if (ImGui::Selectable(c.c_str(), c == cur)) {
              nv = c;
              changed = true;
            }
          }
          ImGui::EndCombo();
        }
        break;
      }
      case oi::ParamType::Text: {
        char buf[512];
        std::snprintf(buf, sizeof buf, "%s", std::get<std::string>(v).c_str());
        if (ImGui::InputText("##v", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue)) {
          nv = std::string(buf);
          changed = true;
        }
        break;
      }
    }
    // Interactive edits (spec 13.4): values apply live, only start and end are logged.
    if (ImGui::IsItemActivated()) settings.begin_edit(d.path);
    if (changed) {
      const std::string err = settings.set(d.path, nv, oi::ChangeOrigin::Ui);
      if (!err.empty()) notify(err, true);
    }
    if (ImGui::IsItemDeactivated()) settings.end_edit(d.path);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) {
      setting_tooltip(d, locked, modified);
    }
    // Right-click: reset to the default.
    if (ImGui::BeginPopupContextItem("reset")) {
      ImGui::BeginDisabled(!modified || locked);
      if (ImGui::MenuItem("Reset to default")) {
        const std::string err = settings.set(d.path, d.default_value, oi::ChangeOrigin::Ui);
        if (!err.empty()) notify(err, true);
      }
      ImGui::EndDisabled();
      ImGui::EndPopup();
    }
    ImGui::PopID();
  }

  static std::string value_text(const oi::Value& v) {
    if (const auto* d = std::get_if<double>(&v)) {
      char b[32];
      std::snprintf(b, sizeof b, "%g", *d);
      return b;
    }
    if (const auto* i = std::get_if<std::int64_t>(&v)) return std::to_string(*i);
    if (const auto* b = std::get_if<bool>(&v)) return *b ? "on" : "off";
    if (const auto* s = std::get_if<std::string>(&v)) return *s;
    return {};
  }

  static void setting_tooltip(const oi::ParamDesc& d, bool locked, bool modified) {
    std::string text = d.help.empty() ? humanize(d.path) : d.help;
    if (!d.units.empty()) text += "\nUnits: " + d.units;
    if (modified) text += "\nDefault: " + value_text(d.default_value) + " (right-click to reset)";
    if (locked) text += "\nStop tracking to change this.";
    text += "\n" + d.path;
    ui::tooltip("%s", text.c_str());
  }

  void draw_tools_tab() {
    // Event marker.
    ui::begin_card("events");
    ui::card_title("Mark an event");
    ui::caption("Adds a line to the event log, saved with the recording. Press Enter to add.");
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (ImGui::InputTextWithHint("##event", "e.g. stimulus on", event_, sizeof event_, ImGuiInputTextFlags_EnterReturnsTrue) &&
        event_[0]) {
      run("event.add", {{"message", std::string(event_)}, {"source", "ui"}});
      event_[0] = 0;
      ImGui::SetKeyboardFocusHere(-1);
    }
    ui::end_card();
    ImGui::Spacing();

    // Latency test.
    ui::begin_card("latency");
    ui::card_title("Latency test");
    ui::caption("Closed-loop latency after Anderson, Cooper & Otero-Millan (2026). For now on a simulated camera "
                "and display, whose true latency is known.");
    ImGui::Spacing();
    if (ImGui::BeginTable("lat", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "Display rate");
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputDouble("##hz", &latency_display_hz_, 0, 0, "%.0f Hz");
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "Added delay");
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputDouble("##delay", &latency_added_ms_, 0, 0, "%.1f ms");
      ImGui::EndTable();
    }
    const bool busy = latency_running_.load();
    if (ui::icon_button("runlat", Icon::Play, busy ? "Running…" : "Run test (6 s)", Tone::Primary, idle() && !busy, 0,
                        ImGui::GetContentRegionAvail().x)) {
      start_latency_test();
    }
    if (!idle() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::tooltip("Stop tracking first.");
    {
      std::lock_guard lock(latency_mutex_);
      if (latency_view_.done) {
        ImGui::Spacing();
        if (!latency_view_.error.empty()) {
          ImGui::PushStyleColor(ImGuiCol_Text, col::kBad);
          ImGui::TextWrapped("%s", latency_view_.error.c_str());
          ImGui::PopStyleColor();
        } else if (ImGui::BeginTable("latres", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
          const auto& r = latency_view_.r;
          auto row = [](const char* name, const char* fmt, double value, bool strong = false) {
            ImGui::TableNextColumn();
            ImGui::TextColored(col::vec(col::kTextDim), "%s", name);
            ImGui::TableNextColumn();
            ImGui::PushFont(ui::fonts().mono);
            ImGui::TextColored(col::vec(strong ? col::kText : col::kTextDim), fmt, value);
            ImGui::PopFont();
          };
          row("True latency", "%.2f ms", latency_view_.truth * 1e3);
          row("Measured (median)", "%.2f ms", r.median * 1e3, true);
          row("  sd", "%.2f ms", r.sd * 1e3);
          row("  95th percentile", "%.2f ms", r.p95 * 1e3);
          row("Alignment", "%.2f ms", r.alignment * 1e3);
          row("Velocity-based", "%.2f ms", r.velocity_median * 1e3);
          row("Display updates", "%.0f", static_cast<double>(r.updates));
          ImGui::EndTable();
        }
      }
    }
    ui::end_card();
    ImGui::Spacing();

    // Connections.
    ui::begin_card("remote");
    ui::card_title("Connections");
    ui::caption("Other programs (MATLAB, Python, stimulus software) can control OpenIris and read samples here.");
    ImGui::Spacing();
    if (ImGui::BeginTable("ep", 2, ImGuiTableFlags_SizingStretchProp)) {
      for (const auto& e : endpoints_) {
        ImGui::TableNextColumn();
        ui::dot_text(e.ok ? col::kGood : col::kTextFaint, "%s", e.name.c_str());
        ImGui::TableNextColumn();
        ImGui::PushFont(ui::fonts().mono);
        ImGui::PushStyleColor(ImGuiCol_Text, col::kTextDim);
        ImGui::TextWrapped("%s", e.address.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
      }
      ImGui::EndTable();
    }
    if (remote_) ui::caption("%zu client%s connected.", remote_->clients(), remote_->clients() == 1 ? "" : "s");
    ui::end_card();
    ImGui::Spacing();

    // Shortcuts.
    ui::begin_card("keys");
    ui::card_title("Keyboard");
    if (ImGui::BeginTable("keys", 2, ImGuiTableFlags_SizingStretchProp)) {
      auto key = [](const char* k, const char* what) {
        ImGui::TableNextColumn();
        ImGui::PushFont(ui::fonts().mono);
        ImGui::TextUnformatted(k);
        ImGui::PopFont();
        ImGui::TableNextColumn();
        ImGui::TextColored(col::vec(col::kTextDim), "%s", what);
      };
      key("Enter", "Start or stop tracking");
      key("Space", "Start or stop; pause videos");
      key("R", "Start or stop recording");
      key("Left/Right", "Step one frame (paused video)");
      ImGui::EndTable();
    }
    ui::end_card();
  }

  void start_latency_test() {
    if (latency_thread_.joinable()) latency_thread_.join();
    latency_running_ = true;
    {
      std::lock_guard lock(latency_mutex_);
      latency_view_ = {};
    }
    latency_thread_ = std::thread([this, hz = latency_display_hz_, added = latency_added_ms_] {
      oi::LatencySimulation sim;
      sim.display_rate = std::max(10.0, hz);
      sim.added_delay = std::max(0.0, added) / 1000.0;
      LatencyView view;
      try {
        view.r = oi::run_latency_simulation(tracker_, sim, 6.0, &view.truth);
      } catch (const std::exception& e) {
        view.error = std::string("Latency test failed: ") + e.what();
      }
      view.done = true;
      std::lock_guard lock(latency_mutex_);
      latency_view_ = view;
      latency_running_ = false;
    });
  }

  // ---- Main area ----

  void draw_main() {
    if (!stats_.error.empty() && stats_.state == oi::State::Error) {
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::rgb(0xE5484D, 40));
      ImGui::BeginChild("err", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
      ImGui::PushStyleColor(ImGuiCol_Text, col::kRecordHover);
      ImGui::TextWrapped("Stopped by an error: %s", stats_.error.c_str());
      ImGui::PopStyleColor();
      ImGui::EndChild();
      ImGui::PopStyleColor();
    }
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool playback = stats_.seekable && running();
    const float playback_h = playback ? ImGui::GetFrameHeight() + 26 : 0;
    const float traces_h = std::max(260.0f, avail.y * 0.42f);
    const float cams_h = avail.y - traces_h - playback_h - ImGui::GetStyle().ItemSpacing.y * (playback ? 2 : 1);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
    ImGui::BeginChild("cams", ImVec2(0, cams_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    draw_cameras();
    ImGui::EndChild();
    if (playback) {
      ImGui::BeginChild("playback", ImVec2(0, playback_h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
      draw_playback();
      ImGui::EndChild();
    }
    ImGui::BeginChild("traces", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
    draw_traces();
    ImGui::EndChild();
    ImGui::PopStyleColor();
  }

  void draw_cameras() {
    const auto frames = tracker_.latest_frames();
    const auto sample = tracker_.latest_sample();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (frames.empty() || !running()) {
      // Empty state: say what to do.
      const std::string busy = busy_ ? busy_text() : std::string();
      const char* title = busy_ ? busy.c_str() : idle() ? "Ready when you are" : "Starting the cameras…";
      ImGui::PushFont(ui::fonts().large);
      const ImVec2 ts = ImGui::CalcTextSize(title);
      ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f, avail.y * 0.5f - ts.y - 30));
      ImGui::TextUnformatted(title);
      ImGui::PopFont();
      if (idle() && !busy_) {
        std::string src = "Source: " + source_title(stats_.source);
        const ImVec2 ss = ImGui::CalcTextSize(src.c_str());
        ImGui::SetCursorPosX((avail.x - ss.x) * 0.5f);
        ImGui::TextColored(col::vec(col::kTextDim), "%s", src.c_str());
        ImGui::Spacing();
        const float bw = 170;
        ImGui::SetCursorPosX((avail.x - bw) * 0.5f);
        if (ui::icon_button("bigstart", Icon::Play, "Start tracking", Tone::Primary, (can("tracking.start") && !busy_), 40, bw)) {
          run("tracking.start");
        }
        ImGui::Spacing();
        const char* hint = "Choose a profile or source in Setup, or drop videos here.";
        ImGui::PushFont(ui::fonts().small);
        const ImVec2 hs = ImGui::CalcTextSize(hint);
        ImGui::SetCursorPosX((avail.x - hs.x) * 0.5f);
        ImGui::TextColored(col::vec(col::kTextFaint), "%s", hint);
        ImGui::PopFont();
      }
      return;
    }
    if (textures_.size() < frames.size()) textures_.resize(frames.size());
    const float gap = 10.0f;
    const float pad = 10.0f;
    const float cell_w = (avail.x - 2 * pad - gap * static_cast<float>(frames.size() - 1)) / static_cast<float>(frames.size());
    const float cell_h = avail.y - 2 * pad;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (std::size_t c = 0; c < frames.size(); ++c) {
      if (!frames[c]) continue;
      const oi::Frame& f = *frames[c];
      textures_[c].update(f);
      const float scale = std::min(cell_w / static_cast<float>(f.width()), cell_h / static_cast<float>(f.height()));
      const ImVec2 sz(static_cast<float>(f.width()) * scale, static_cast<float>(f.height()) * scale);
      const float cell_x = origin.x + pad + static_cast<float>(c) * (cell_w + gap);
      const ImVec2 p0(cell_x + (cell_w - sz.x) * 0.5f, origin.y + pad + (cell_h - sz.y) * 0.5f);
      const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
      dl->AddImageRounded(static_cast<ImTextureID>(static_cast<intptr_t>(textures_[c].id)), p0, p1, ImVec2(0, 0),
                          ImVec2(1, 1), IM_COL32_WHITE, 8.0f);
      // Which eye(s) this camera shows.
      std::string eyes;
      bool lost = false;
      if (sample) {
        for (const auto& eye : sample->eyes) {
          if (eye.camera != static_cast<int>(c)) continue;
          eyes += eyes.empty() ? "" : " + ";
          eyes += eye.eye == oi::Eye::Left ? "Left eye" : "Right eye";
          if (eye.tracked) {
            draw_overlay(p0, scale, f.info().roi, eye);
            if (!eye.pupil.good()) lost = true;
          }
        }
      }
      if (eyes.empty()) eyes = "Camera " + std::to_string(c);
      chip(ImVec2(p0.x + 10, p0.y + 10), eyes.c_str(), c == 0 ? col::kLeft : col::kRight);
      if (lost) chip(ImVec2(p0.x + 10, p0.y + 40), "Pupil not found", col::kWarn);
      char info[64];
      std::snprintf(info, sizeof info, "frame %llu", static_cast<unsigned long long>(f.info().frame_number));
      ImGui::PushFont(ui::fonts().mono);
      const ImVec2 is = ImGui::CalcTextSize(info);
      ImGui::PopFont();
      chip(ImVec2(p1.x - is.x - 26, p1.y - is.y - 18), info, 0, ui::fonts().mono);
    }
  }

  /// A small dark label over the camera image, with an optional colored dot.
  static void chip(ImVec2 at, const char* text, ImU32 dot, ImFont* font = nullptr) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!font) font = ui::fonts().small;
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float fs = ImGui::GetFontSize();
    ImGui::PopFont();
    const float dot_w = dot ? 14.0f : 0.0f;
    const ImVec2 b(at.x + ts.x + dot_w + 16, at.y + ts.y + 8);
    dl->AddRectFilled(at, b, IM_COL32(10, 12, 16, 190), (b.y - at.y) * 0.5f);
    if (dot) dl->AddCircleFilled(ImVec2(at.x + 12, (at.y + b.y) * 0.5f), 3.5f, dot);
    dl->AddText(font, fs, ImVec2(at.x + 8 + dot_w, at.y + 4), col::kText, text);
  }

  static std::string source_title(const std::string& name) {
    if (name == "synthetic") return "synthetic eyes";
    if (name == "samples") return "sample videos (looping)";
    if (name == "video") return "video files";
    if (name == "recording") return "recorded session";
    if (name == "webcam") return "webcam";
    return name;
  }

  static void draw_overlay(ImVec2 p0, float scale, const oi::Rect& roi, const oi::EyeResult& eye) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto to_screen = [&](double x, double y) {
      // +0.5: pixel centers are at integer coordinates (spec 9.1).
      return ImVec2(p0.x + static_cast<float>((x - roi.x + 0.5) * scale), p0.y + static_cast<float>((y - roi.y + 0.5) * scale));
    };
    // Glints: yellow rings.
    for (int g = 0; g < eye.glints.count; ++g) {
      const auto& gl = eye.glints.items[static_cast<std::size_t>(g)];
      const float r = std::max(4.0f, static_cast<float>(gl.size * scale * 0.5 + 3.0));
      dl->AddCircle(to_screen(gl.x, gl.y), r, IM_COL32(255, 214, 10, 230), 0, 1.5f);
    }
    const oi::PupilMeasure& m = eye.pupil;
    if (!m.good()) return;
    const ImU32 green = IM_COL32(52, 211, 153, 255);
    const ImU32 shadow = IM_COL32(0, 0, 0, 110);
    const ImU32 red = IM_COL32(248, 113, 113, 255);
    // Radial shape: the contour, with gaps where the edge wasn't seen.
    for (int pass = 0; pass < 2; ++pass) {
      for (int i = 0; i < m.angles; ++i) {
        const int j = (i + 1) % m.angles;
        const float ri = m.radii[static_cast<std::size_t>(i)];
        const float rj = m.radii[static_cast<std::size_t>(j)];
        if (std::isnan(ri) || std::isnan(rj)) continue;
        const double ti = m.angle(i);
        const double tj = m.angle(j);
        dl->AddLine(to_screen(m.cx + ri * std::cos(ti), m.cy + ri * std::sin(ti)),
                    to_screen(m.cx + rj * std::cos(tj), m.cy + rj * std::sin(tj)), pass == 0 ? shadow : green,
                    pass == 0 ? 4.0f : 2.0f);
      }
    }
    for (int i = 0; i < m.angles; ++i) {
      if (!std::isnan(m.radii[static_cast<std::size_t>(i)])) continue;
      const double t = m.angle(i);
      const double r = m.diameter / 2.0;
      dl->AddCircleFilled(to_screen(m.cx + r * std::cos(t), m.cy + r * std::sin(t)), 2.5f, red);
    }
    const ImVec2 c = to_screen(m.cx, m.cy);
    dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), green, 1.5f);
    dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), green, 1.5f);
  }

  void draw_playback() {
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 1);
    if (ui::icon_button("back", Icon::StepBack, nullptr, Tone::Ghost, true, fh)) run("playback.step", {{"frames", -1}});
    if (ImGui::IsItemHovered()) ui::tooltip("Previous frame (←)");
    ImGui::SameLine(0, 4);
    if (stats_.paused) {
      if (ui::icon_button("play", Icon::Play, nullptr, Tone::Primary, true, fh)) run("playback.play");
      if (ImGui::IsItemHovered()) ui::tooltip("Play (Space)");
    } else {
      if (ui::icon_button("pause", Icon::Pause, nullptr, Tone::Neutral, true, fh)) run("playback.pause");
      if (ImGui::IsItemHovered()) ui::tooltip("Pause (Space). While paused, changing a setting re-processes the frame.");
    }
    ImGui::SameLine(0, 4);
    if (ui::icon_button("fwd", Icon::StepForward, nullptr, Tone::Ghost, true, fh)) run("playback.step", {{"frames", 1}});
    if (ImGui::IsItemHovered()) ui::tooltip("Next frame (→)");
    ImGui::SameLine(0, 12);
    char counter[64];
    std::snprintf(counter, sizeof counter, "%lld / %lld", static_cast<long long>(stats_.position),
                  static_cast<long long>(std::max<std::int64_t>(0, stats_.frame_count - 1)));
    ImGui::PushFont(ui::fonts().mono);
    const float cw = ImGui::CalcTextSize("000000 / 000000").x;
    ImGui::PopFont();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - cw - 12);
    int pos = static_cast<int>(stats_.position);
    const int max_pos = static_cast<int>(std::max<std::int64_t>(0, stats_.frame_count - 1));
    ImGui::PushStyleVar(ImGuiStyleVar_GrabMinSize, 14);
    if (ImGui::SliderInt("##seek", &pos, 0, max_pos, "")) run("playback.seek", {{"position", pos}});
    ImGui::PopStyleVar();
    ImGui::SameLine(0, 12);
    ImGui::AlignTextToFramePadding();
    ImGui::PushFont(ui::fonts().mono);
    ImGui::TextColored(col::vec(col::kTextDim), "%s", counter);
    ImGui::PopFont();
  }

  void draw_traces() {
    // Header: title and options.
    ImGui::PushFont(ui::fonts().body);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Pupil");
    ImGui::PopFont();
    ImGui::SameLine(0, 16);
    legend_toggle("Left eye", col::kLeft, &show_left_);
    ImGui::SameLine(0, 12);
    legend_toggle("Right eye", col::kRight, &show_right_);
    const float combo_w = 90;
    ImGui::SameLine(ImGui::GetWindowWidth() - combo_w - ImGui::GetStyle().WindowPadding.x);
    ImGui::SetNextItemWidth(combo_w);
    const double windows[] = {2, 5, 10};
    char current[16];
    std::snprintf(current, sizeof current, "%.0f s", trace_window_);
    if (ImGui::BeginCombo("##window", current)) {
      for (double w : windows) {
        char l[16];
        std::snprintf(l, sizeof l, "%.0f s", w);
        if (ImGui::Selectable(l, w == trace_window_)) trace_window_ = w;
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ui::tooltip("How much time the traces show.");

    const double t_now = oi::now();
    const double window = trace_window_;
    const auto points = tracker_.trace_since(t_now - window, 2000);  // the screen can't show more
    const std::size_t n = points.size();
    std::vector<double> t(n), lx(n), ly(n), rx(n), ry(n), ld(n), rd(n);
    for (std::size_t i = 0; i < n; ++i) {
      const auto& p = points[i];
      t[i] = p.t - t_now;
      lx[i] = p.x[0];
      ly[i] = p.y[0];
      rx[i] = p.x[1];
      ry[i] = p.y[1];
      ld[i] = p.d[0];
      rd[i] = p.d[1];
    }
    const int count = static_cast<int>(n);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float pos_h = (avail.y - 4) * 0.58f;
    const ImPlotFlags pf = ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText | ImPlotFlags_NoLegend;
    const ImPlotAxisFlags xf = ImPlotAxisFlags_NoLabel;
    auto line = [&](const char* name, ImU32 c, const std::vector<double>& y) {
      ImPlot::SetNextLineStyle(col::vec(c));
      ImPlot::PlotLine(name, t.data(), y.data(), count);
    };
    if (ImPlot::BeginPlot("##position", ImVec2(-1, pos_h), pf)) {
      ImPlot::SetupAxes(nullptr, "position (px)", xf | ImPlotAxisFlags_NoTickLabels, ImPlotAxisFlags_AutoFit);
      ImPlot::SetupAxisLimits(ImAxis_X1, -window, 0, ImPlotCond_Always);
      if (show_left_) {
        line("left x", col::kLeft, lx);
        line("left y", col::kLeftLight, ly);
      }
      if (show_right_) {
        line("right x", col::kRight, rx);
        line("right y", col::kRightLight, ry);
      }
      ImPlot::EndPlot();
    }
    if (ImGui::IsItemHovered()) ui::tooltip("Horizontal (x, darker) and vertical (y, lighter) pupil position, in image pixels.");
    if (ImPlot::BeginPlot("##size", ImVec2(-1, -1), pf)) {
      ImPlot::SetupAxes("seconds", "size (px)", xf, ImPlotAxisFlags_AutoFit);
      ImPlot::SetupAxisLimits(ImAxis_X1, -window, 0, ImPlotCond_Always);
      if (show_left_) line("left", col::kLeft, ld);
      if (show_right_) line("right", col::kRight, rd);
      ImPlot::EndPlot();
    }
  }

  static void legend_toggle(const char* label, ImU32 c, bool* on) {
    const float h = ImGui::GetFrameHeight();
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    if (ImGui::InvisibleButton("##t", ImVec2(ts.x + 26, h))) *on = !*on;
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered) dl->AddRectFilled(a, ImVec2(a.x + ts.x + 26, a.y + h), col::kFieldHover, 6);
    const ImVec2 sw(a.x + 6, a.y + h * 0.5f - 1.5f);
    dl->AddRectFilled(sw, ImVec2(sw.x + 12, sw.y + 3), *on ? c : col::kTextFaint, 1.5f);
    dl->AddText(ImVec2(a.x + 22, a.y + (h - ts.y) * 0.5f), *on ? col::kText : col::kTextFaint, label);
    if (hovered) ui::tooltip(*on ? "Click to hide" : "Click to show");
  }

  // ---- Status bar and details ----

  void draw_status_bar(float h) {
    const auto& s = stats_;
    ImGui::PushFont(ui::fonts().small);
    const float y = (h - ImGui::GetTextLineHeight()) * 0.5f;
    std::uint64_t gaps = 0;
    for (auto g : s.camera_gaps) gaps += g;
    const std::uint64_t dropped = gaps + s.pool_exhausted + s.recorder.framesets_dropped;
    auto item = [&](ImU32 dot, const char* text, const char* help) {
      ImGui::SetCursorPosY(y);
      ui::dot_text(dot, "%s", text);
      if (ImGui::IsItemHovered()) ui::tooltip("%s", help);
      ImGui::SameLine(0, 22);
    };
    char buf[128];
    std::snprintf(buf, sizeof buf, "Source: %s", source_title(s.source).c_str());
    item(running() ? col::kGood : col::kTextFaint, buf, "Where the images come from. Change it in Setup.");
    if (running()) {
      const double p999 = s.latency.p999 * 1e3;
      const ImU32 lat_col = !(p999 == p999) ? col::kTextFaint : p999 < 2 ? col::kGood : p999 < 5 ? col::kWarn : col::kBad;
      std::snprintf(buf, sizeof buf, "Latency 99.9%%: %.2f ms", p999);
      item(lat_col, buf, "Frame arrival to sample published, for 99.9% of the last 10 000 samples. Target: under 2 ms.");
      std::snprintf(buf, sizeof buf, "Dropped: %llu", static_cast<unsigned long long>(dropped));
      item(dropped == 0 ? col::kGood : col::kBad, buf,
           "Frames lost anywhere: missing from a camera, no free memory, or not recorded. Should stay 0.");
      std::snprintf(buf, sizeof buf, "Pipeline: %.2f ms", s.process_time_median * 1e3);
      item(col::kTextFaint, buf, "Median processing time per frame set (both eyes).");
    }
    if (s.recording) {
      const double ratio =
          s.recorder.stored_bytes ? static_cast<double>(s.recorder.raw_bytes) / static_cast<double>(s.recorder.stored_bytes) : 0;
      std::snprintf(buf, sizeof buf, "Recorded %llu frames (%.1fx compression)",
                    static_cast<unsigned long long>(s.recorder.framesets_written), ratio);
      item(col::kRecord, buf, s.recording_folder.c_str());
    }
    if (remote_) {
      std::snprintf(buf, sizeof buf, "%zu remote client%s", remote_->clients(), remote_->clients() == 1 ? "" : "s");
      item(remote_->clients() > 0 ? col::kAccent : col::kTextFaint, buf, "Programs connected through JSON-RPC. See Tools.");
    }
    // Details button on the right.
    const char* label = show_details_ ? "Hide details" : "Details";
    const float bw = ImGui::CalcTextSize(label).x + 20;
    ImGui::SameLine(ImGui::GetWindowWidth() - bw - 12);
    ImGui::SetCursorPosY((h - 22) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10, 3));
    ImGui::PushStyleColor(ImGuiCol_Button, col::rgb(0, 0));
    if (ImGui::Button(label)) show_details_ = !show_details_;
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopFont();
  }

  void draw_details_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(560, 460), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 580, vp->WorkPos.y + vp->WorkSize.y - 500),
                            ImGuiCond_FirstUseEver);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("Details", &show_details_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
      const auto& s = stats_;
      if (ImGui::BeginTabBar("##det")) {
        if (ImGui::BeginTabItem("Engine")) {
          std::uint64_t grabbed = 0;
          std::uint64_t gaps = 0;
          for (auto g : s.grabbed) grabbed += g;
          for (auto g : s.camera_gaps) gaps += g;
          if (ImGui::BeginTable("eng", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
            auto row = [](const char* name, const char* fmt, auto... args) {
              ImGui::TableNextColumn();
              ImGui::TextColored(col::vec(col::kTextDim), "%s", name);
              ImGui::TableNextColumn();
              ImGui::PushFont(ui::fonts().mono);
              ImGui::Text(fmt, args...);
              ImGui::PopFont();
            };
            auto ull = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
            row("Live rate", "%.0f Hz", s.live_rate);
            row("Frame sets", "%.0f Hz", s.frameset_rate);
            row("Frames grabbed", "%llu", ull(grabbed));
            row("Camera gaps", "%llu", ull(gaps));
            row("Unpaired frames", "%llu", ull(s.unpaired));
            row("Live skipped", "%llu", ull(s.live_skipped));
            row("Frame pool", "%zu / %zu in use", s.pool_in_use, s.pool_capacity);
            row("Pool exhausted", "%llu", ull(s.pool_exhausted));
            row("Latency median", "%.3f ms", s.latency.median * 1e3);
            row("Latency 99%", "%.3f ms", s.latency.p99 * 1e3);
            row("Latency 99.9%", "%.3f ms", s.latency.p999 * 1e3);
            row("Latency max", "%.3f ms", s.latency.max * 1e3);
            row("Pipeline (median)", "%.3f ms", s.process_time_median * 1e3);
            if (s.recording) {
              row("Recorded", "%llu", ull(s.recorder.framesets_written));
              row("Not recorded", "%llu", ull(s.recorder.framesets_dropped));
              row("Recorder queue", "%zu (peak %zu of %zu)", s.recorder.queue_depth, s.recorder.queue_peak,
                  s.recorder.queue_capacity);
            }
            ImGui::EndTable();
          }
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Events")) {
          const auto events = tracker_.recent_events();
          ImGui::BeginChild("evlog");
          ImGui::PushFont(ui::fonts().mono);
          for (auto it = events.rbegin(); it != events.rend() && it - events.rbegin() < 200; ++it) {
            ImGui::TextColored(col::vec(col::kTextFaint), "%9.3f", it->time);
            ImGui::SameLine();
            ImGui::TextColored(col::vec(col::kAccent), "%-10s", it->source.c_str());
            ImGui::SameLine();
            ImGui::TextUnformatted(it->message.c_str());
          }
          ImGui::PopFont();
          ImGui::EndChild();
          ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
      }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }

  void draw_toasts(ImVec2 corner) {
    std::lock_guard lock(toast_mutex_);
    const double now = oi::now();
    toasts_.erase(std::remove_if(toasts_.begin(), toasts_.end(),
                                 [&](const Toast& t) { return now - t.time > (t.error ? 8.0 : 4.0); }),
                  toasts_.end());
    float y = corner.y - 14;
    for (int i = static_cast<int>(toasts_.size()) - 1; i >= 0; --i) {
      const Toast& t = toasts_[static_cast<std::size_t>(i)];
      const double age = now - t.time;
      const double life = t.error ? 8.0 : 4.0;
      const float alpha = static_cast<float>(std::min({1.0, age * 6.0, (life - age) * 2.0}));
      ImGui::SetNextWindowPos(ImVec2(corner.x - 16, y), ImGuiCond_Always, ImVec2(1, 1));
      ImGui::SetNextWindowBgAlpha(0.97f * alpha);
      ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(420, 400));
      ImGui::PushStyleVar(ImGuiStyleVar_Alpha, alpha);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
      ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
      ImGui::PushStyleColor(ImGuiCol_Border, t.error ? col::rgb(0xE5484D, 150) : col::kBorder);
      char id[32];
      std::snprintf(id, sizeof id, "##toast%d", i);
      ImGui::Begin(id, nullptr,
                   ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                       ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
      ui::dot_text(t.error ? col::kBad : col::kGood, "%s", "");
      ImGui::SameLine(0, 4);
      ImGui::PushTextWrapPos(380);
      ImGui::TextUnformatted(t.text.c_str());
      ImGui::PopTextWrapPos();
      if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(0)) toasts_[static_cast<std::size_t>(i)].time = now - life;
      y -= ImGui::GetWindowHeight() + 8;
      ImGui::End();
      ImGui::PopStyleColor(2);
      ImGui::PopStyleVar(2);
    }
  }

  oi::Tracker tracker_;
  std::unique_ptr<oi::RemoteServer> remote_;
  std::unique_ptr<oi::LegacyServer> legacy_;
  std::unique_ptr<oi::ShmWriter> shm_;
  std::vector<Endpoint> endpoints_;
  std::thread latency_thread_;
  std::mutex latency_mutex_;
  std::atomic<bool> latency_running_{false};
  LatencyView latency_view_;
  double latency_display_hz_ = 144;
  double latency_added_ms_ = 0;
  oi::TrackerStats stats_;
  std::vector<CameraTexture> textures_;
  std::vector<Toast> toasts_;
  std::mutex toast_mutex_;
  std::string error_;
  std::mutex error_mutex_;
  std::thread worker_;
  std::atomic<bool> busy_{false};
  std::mutex busy_mutex_;
  std::string busy_text_;
  std::string last_source_;
  std::string last_recording_;
  bool was_recording_ = false;
  double recording_started_ = 0;
  bool have_samples_ = false;
  SourceKind source_choice_ = SourceKind::Synthetic;
  int tab_request_ = -1;
  int webcam_index_ = 0;
  bool show_details_ = false;
  bool show_left_ = true;
  bool show_right_ = true;
  double trace_window_ = 5;
  char video_left_[512] = {};
  char video_right_[512] = {};
  char recording_folder_[512] = {};
  char session_[128] = {};
  char profile_name_[128] = "My profile";
  char event_[256] = {};
  char settings_filter_[128] = {};
};

App* g_app = nullptr;

void glfw_error(int code, const char* message) { std::fprintf(stderr, "GLFW error %d: %s\n", code, message); }

void glfw_drop(GLFWwindow*, int count, const char** paths) {
  if (!g_app) return;
  std::vector<std::string> list(paths, paths + count);
  g_app->on_drop(list);
}

// Saves the framebuffer as a binary PPM (convertible with any image tool).
void save_screenshot(const std::string& path, int w, int h) {
  std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
  glPixelStorei(GL_PACK_ALIGNMENT, 1);
  glReadPixels(0, 0, w, h, GL_RGB, GL_UNSIGNED_BYTE, px.data());
  FILE* f = std::fopen(path.c_str(), "wb");
  if (!f) return;
  std::fprintf(f, "P6\n%d %d\n255\n", w, h);
  for (int y = h - 1; y >= 0; --y) std::fwrite(px.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(w) * 3, 1, static_cast<std::size_t>(w) * 3, f);
  std::fclose(f);
}

}  // namespace

// Usage: openiris2 [--smoke SECONDS] [--videos | --profile NAME] [--idle] [--tab N] [--screenshot FILE.ppm]
//   --smoke       start tracking automatically, quit after SECONDS, print the status (for tests)
//   --videos      with --smoke: use the sample videos (looping) instead of synthetic eyes
//   --profile     load this profile first
//   --idle        with --smoke: don't start tracking (to see the idle screen)
//   --tab N       open sidebar tab N (0 setup, 1 settings, 2 tools)
//   --screenshot  with --smoke: save the last frame drawn
int main(int argc, char** argv) {
  double smoke = 0;
  bool videos = false;
  bool stay_idle = false;
  std::string screenshot;
  std::string profile;
  int tab = -1;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--smoke" && i + 1 < argc) smoke = std::atof(argv[++i]);
    else if (a == "--videos") videos = true;
    else if (a == "--idle") stay_idle = true;
    else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
    else if (a == "--tab" && i + 1 < argc) tab = std::atoi(argv[++i]);
    else if (a == "--screenshot" && i + 1 < argc) screenshot = argv[++i];
  }
  glfwSetErrorCallback(glfw_error);
  if (!glfwInit()) return 1;
#if defined(__APPLE__)
  const char* glsl = "#version 150";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#else
  const char* glsl = "#version 130";
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif
  GLFWwindow* window = glfwCreateWindow(1440, 900, "OpenIris 2", nullptr, nullptr);
  if (!window) return 1;
  glfwSetWindowSizeLimits(window, 1000, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;

  // Sharp text on every screen. macOS: windows are in points and the framebuffer in pixels, so
  // glyphs are rendered at the pixel ratio and shown at 1/ratio. Windows and Linux: the window is
  // in pixels, so everything is scaled up by the monitor's content scale.
  float raster = 1.0f;
  float scale = 1.0f;
  {
    int ww = 0;
    int fw = 0;
    int h = 0;
    glfwGetWindowSize(window, &ww, &h);
    glfwGetFramebufferSize(window, &fw, &h);
    float sx = 1.0f;
    float sy = 1.0f;
    glfwGetWindowContentScale(window, &sx, &sy);
#if defined(__APPLE__)
    raster = ww > 0 ? std::max(1.0f, static_cast<float>(fw) / static_cast<float>(ww)) : 1.0f;
#else
    scale = std::max(1.0f, sx);
#endif
  }
  ui::load_fonts(raster, scale);
  ui::apply_theme(scale);
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init(glsl);

  int exit_code = 0;
  {
    App app;
    g_app = &app;
    glfwSetDropCallback(window, glfw_drop);
    if (!profile.empty()) app.load_profile(profile);
    if (tab >= 0) app.select_tab(tab);
    const double t_start = oi::now();
    bool started = false;
    while (!glfwWindowShouldClose(window)) {
      if (smoke > 0) {
        const double t = oi::now() - t_start;
        if (!started && t > 0.3) {
          started = true;
          if (videos) app.command("source.samples");
          if (!stay_idle) app.command("tracking.start");
          if (!app.last_error().empty()) {
            std::fprintf(stderr, "smoke: %s\n", app.last_error().c_str());
            exit_code = 1;
          }
        }
        if (t > smoke) glfwSetWindowShouldClose(window, 1);
      }
      glfwPollEvents();
      ImGui_ImplOpenGL3_NewFrame();
      ImGui_ImplGlfw_NewFrame();
      ImGui::NewFrame();
      app.draw();
      ImGui::Render();
      int w = 0;
      int h = 0;
      glfwGetFramebufferSize(window, &w, &h);
      glViewport(0, 0, w, h);
      const ImVec4 bg = col::vec(col::kBackground);
      glClearColor(bg.x, bg.y, bg.z, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      if (!screenshot.empty() && glfwWindowShouldClose(window)) save_screenshot(screenshot, w, h);
      glfwSwapBuffers(window);
    }
    if (smoke > 0) std::printf("%s\n", app.status().dump(2).c_str());
    g_app = nullptr;
    app.shutdown();
  }

  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
  return exit_code;
}
