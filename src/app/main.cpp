// OpenIris 2: the user interface (spec 18). Dear ImGui + ImPlot, in the same process as the core.
//
// Every action goes through the command registry, so everything done here can later be done
// remotely. The UI redraws at the display's rate and never blocks the live path: it reads the
// latest frames and samples the engine publishes.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <string>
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

namespace fs = std::filesystem;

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

// ---- The app ----

class App {
 public:
  App() {
    // Sample videos from the OpenIris repository, if they're next to this one.
    const char* home = std::getenv("HOME");
    const fs::path samples = fs::path(home ? home : ".") / "Documents/GitHub/OpenIris/sample-videos";
    std::snprintf(video_left_, sizeof video_left_, "%s", (samples / "JorgeLeft.mp4").string().c_str());
    std::snprintf(video_right_, sizeof video_right_, "%s", (samples / "JorgeRight.mp4").string().c_str());
    std::snprintf(session_, sizeof session_, "session");

    // Remote control (spec 14): localhost only unless the settings say otherwise.
    oi::declare_remote_settings(tracker_.settings());
    bool enabled = false;
    const auto config = oi::remote_config(tracker_.settings(), &enabled);
    if (enabled) {
      try {
        remote_ = std::make_unique<oi::RemoteServer>(tracker_, config);
        remote_status_ = "Remote: " + config.bind + ":" + std::to_string(remote_->port());
      } catch (const std::exception& e) {
        remote_status_ = std::string("Remote control unavailable: ") + e.what();
      }
    } else {
      remote_status_ = "Remote control off";
    }
    if (std::get<bool>(tracker_.settings().snapshot()->value(tracker_.settings().index_of("remote.shm")))) {
      try {
        shm_ = std::make_unique<oi::ShmWriter>(tracker_);
        remote_status_ += "   shared memory: " + shm_->name();
      } catch (const std::exception& e) {
        remote_status_ += std::string("   shared memory unavailable: ") + e.what();
      }
    }
    bool legacy = false;
    const auto legacy_cfg = oi::legacy_config(tracker_.settings(), &legacy);
    if (legacy) {
      try {
        legacy_ = std::make_unique<oi::LegacyServer>(tracker_, legacy_cfg);
        remote_status_ += "   OpenIris protocol: TCP " + std::to_string(legacy_->tcp_port()) + ", UDP " +
                          std::to_string(legacy_->udp_port());
      } catch (const std::exception& e) {
        remote_status_ += std::string("   OpenIris protocol unavailable: ") + e.what();
      }
    }
  }

  void draw() {
    stats_ = tracker_.stats();
    // A non-looping run (offline processing) ended: stop, which closes its session.
    if (stats_.finished && (stats_.state == oi::State::Tracking || stats_.state == oi::State::Recording)) {
      const std::string folder = stats_.recording_folder;
      run("tracking.stop");
      notice_ = folder.empty() ? "Finished: every frame processed." : "Finished. Session saved in " + folder;
      if (!folder.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", folder.c_str());
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float left_w = 360.0f;
    const float status_h = 150.0f;
    const ImVec2 origin = vp->WorkPos;
    const ImVec2 size = vp->WorkSize;
    const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(ImVec2(left_w, size.y));
    ImGui::Begin("OpenIris 2", nullptr, fixed);
    draw_controls();
    ImGui::Separator();
    draw_settings();
    ImGui::End();

    const float main_w = size.x - left_w;
    const float cams_h = (size.y - status_h) * 0.58f;
    ImGui::SetNextWindowPos(ImVec2(origin.x + left_w, origin.y));
    ImGui::SetNextWindowSize(ImVec2(main_w, cams_h));
    ImGui::Begin("Cameras", nullptr, fixed);
    draw_cameras();
    ImGui::End();

    ImGui::SetNextWindowPos(ImVec2(origin.x + left_w, origin.y + cams_h));
    ImGui::SetNextWindowSize(ImVec2(main_w, size.y - status_h - cams_h));
    ImGui::Begin("Traces", nullptr, fixed);
    draw_traces();
    ImGui::End();

    ImGui::SetNextWindowPos(ImVec2(origin.x + left_w, origin.y + size.y - status_h));
    ImGui::SetNextWindowSize(ImVec2(main_w, status_h));
    ImGui::Begin("Status", nullptr, fixed);
    draw_status();
    ImGui::End();
  }

  /// For --smoke: issue a command directly.
  void command(const std::string& name, const oi::Json& params = oi::Json::object()) { run(name, params); }
  [[nodiscard]] const std::string& last_error() const { return error_; }
  [[nodiscard]] oi::Json status() const { return tracker_.stats_json(); }

  void shutdown() {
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
  void run(const std::string& name, const oi::Json& params = oi::Json::object()) {
    try {
      tracker_.commands().invoke(name, params);
      error_.clear();
    } catch (const std::exception& e) {
      error_ = e.what();
    }
  }

  bool button(const char* label, const std::string& command, const oi::Json& params = oi::Json::object()) {
    const bool ok = tracker_.commands().available(command);
    ImGui::BeginDisabled(!ok);
    const bool pressed = ImGui::Button(label);
    ImGui::EndDisabled();
    if (pressed) run(command, params);
    return pressed;
  }

  void draw_controls() {
    const oi::State state = stats_.state;
    ImGui::Text("State: %s", oi::to_string(state));
    if (!stats_.error.empty()) ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", stats_.error.c_str());
    if (!error_.empty()) ImGui::TextColored(ImVec4(1, 0.4f, 0.4f, 1), "%s", error_.c_str());
    if (!notice_.empty()) ImGui::TextWrapped("%s", notice_.c_str());

    if (ImGui::CollapsingHeader("Profile", ImGuiTreeNodeFlags_DefaultOpen)) {
      const auto list = tracker_.profiles();
      const std::string current = tracker_.current_profile();
      ImGui::SetNextItemWidth(230);
      if (ImGui::BeginCombo("##profiles", current.empty() ? "(choose a profile)" : current.c_str())) {
        for (const auto& p : list) {
          const std::string label = p.name + (p.built_in ? "  (built-in)" : "");
          if (ImGui::Selectable(label.c_str(), p.name == current)) {
            try {
              const auto problems = tracker_.load_profile(p.name);
              error_ = problems.empty() ? std::string() : "Some settings didn't apply: " + problems[0];
              notice_ = "Profile loaded: " + p.name;
            } catch (const std::exception& e) {
              error_ = e.what();
            }
          }
          if (ImGui::IsItemHovered() && !p.description.empty()) ImGui::SetTooltip("%s", p.description.c_str());
        }
        ImGui::EndCombo();
      }
      ImGui::SetNextItemWidth(230);
      ImGui::InputText("##profile_name", profile_name_, sizeof profile_name_);
      ImGui::SameLine();
      if (button("Save as", "profile.save", {{"name", std::string(profile_name_)}})) notice_ = std::string("Profile saved: ") + profile_name_;
    }

    if (ImGui::CollapsingHeader("Source", ImGuiTreeNodeFlags_DefaultOpen)) {
      ImGui::Text("Current: %s", stats_.source.c_str());
      button("Synthetic eyes", "source.synthetic");
      ImGui::Spacing();
      ImGui::TextDisabled("Video files (one per camera)");
      ImGui::InputText("Left", video_left_, sizeof video_left_);
      ImGui::InputText("Right", video_right_, sizeof video_right_);
      ImGui::BeginDisabled(!oi::video_files_supported());
      std::vector<std::string> files;
      if (video_left_[0]) files.emplace_back(video_left_);
      if (video_right_[0]) files.emplace_back(video_right_);
      button("Use videos", "source.video", {{"files", files}});
      ImGui::SameLine();
      if (button("Process videos", "processing.run", {{"files", files}, {"name", "processed"}})) notice_ = "Processing…";
      ImGui::EndDisabled();
      if (!oi::video_files_supported()) ImGui::TextDisabled("(this build can't read videos: no OpenCV)");
      ImGui::Spacing();
      ImGui::TextDisabled("Recorded session (folder)");
      ImGui::InputText("Folder", recording_folder_, sizeof recording_folder_);
      button("Use recording", "source.recording", {{"folder", std::string(recording_folder_)}});
      ImGui::SameLine();
      if (button("Process recording", "processing.run", {{"folder", std::string(recording_folder_)}, {"name", "processed"}})) {
        notice_ = "Processing…";
      }
      ImGui::TextDisabled("Process: track from start to end as fast as possible into a new session.");
    }

    if (ImGui::CollapsingHeader("Tracking", ImGuiTreeNodeFlags_DefaultOpen)) {
      button("Start", "tracking.start");
      ImGui::SameLine();
      button("Stop", "tracking.stop");
      ImGui::InputText("Session", session_, sizeof session_);
      if (button("Record", "recording.start", {{"name", std::string(session_)}})) {
        // Remember the folder so it can be played back afterwards.
      }
      ImGui::SameLine();
      if (button("Stop recording", "recording.stop")) {
        if (!last_recording_.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", last_recording_.c_str());
      }
      if (stats_.recording) {
        last_recording_ = stats_.recording_folder;
        ImGui::TextColored(ImVec4(1, 0.3f, 0.3f, 1), "Recording");
        ImGui::TextWrapped("%s", stats_.recording_folder.c_str());
      }
      if (ImGui::InputText("Event", event_, sizeof event_, ImGuiInputTextFlags_EnterReturnsTrue) && event_[0]) {
        run("event.add", {{"message", std::string(event_)}, {"source", "ui"}});
        event_[0] = 0;
      }
    }

    if (ImGui::CollapsingHeader("Latency test")) {
      ImGui::TextWrapped("Closed-loop latency after Anderson, Cooper & Otero-Millan (2026). In v1 on a simulated "
                         "camera and display whose true latency is known.");
      ImGui::SetNextItemWidth(120);
      ImGui::InputDouble("Display Hz", &latency_display_hz_, 0, 0, "%.0f");
      ImGui::SetNextItemWidth(120);
      ImGui::InputDouble("Added delay (ms)", &latency_added_ms_, 0, 0, "%.1f");
      const bool idle = state == oi::State::Idle || state == oi::State::Error;
      ImGui::BeginDisabled(!idle || latency_running_);
      if (ImGui::Button("Run (6 s)")) {
        if (latency_thread_.joinable()) latency_thread_.join();
        latency_running_ = true;
        latency_result_ = "Running…";
        latency_thread_ = std::thread([this, hz = latency_display_hz_, added = latency_added_ms_] {
          oi::LatencySimulation sim;
          sim.display_rate = std::max(10.0, hz);
          sim.added_delay = std::max(0.0, added) / 1000.0;
          char buf[512];
          try {
            double truth = 0;
            const auto r = oi::run_latency_simulation(tracker_, sim, 6.0, &truth);
            std::snprintf(buf, sizeof buf,
                          "True latency %.2f ms\nMatching updates: median %.2f ms, sd %.2f, p95 %.2f (%zu updates)\n"
                          "Alignment %.2f ms, velocity-based %.2f ms",
                          truth * 1e3, r.median * 1e3, r.sd * 1e3, r.p95 * 1e3, r.updates, r.alignment * 1e3,
                          r.velocity_median * 1e3);
          } catch (const std::exception& e) {
            std::snprintf(buf, sizeof buf, "Latency test failed: %s", e.what());
          }
          std::lock_guard lock(latency_mutex_);
          latency_result_ = buf;
          latency_running_ = false;
        });
      }
      ImGui::EndDisabled();
      std::lock_guard lock(latency_mutex_);
      if (!latency_result_.empty()) ImGui::TextWrapped("%s", latency_result_.c_str());
    }

    if (stats_.seekable && (state == oi::State::Tracking || state == oi::State::Recording)) {
      if (ImGui::CollapsingHeader("Playback", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (stats_.paused) {
          button("Play", "playback.play");
        } else {
          button("Pause", "playback.pause");
        }
        ImGui::SameLine();
        button("<", "playback.step", {{"frames", -1}});
        ImGui::SameLine();
        button(">", "playback.step", {{"frames", 1}});
        int pos = static_cast<int>(stats_.position);
        const int max_pos = static_cast<int>(std::max<std::int64_t>(0, stats_.frame_count - 1));
        if (ImGui::SliderInt("Frame", &pos, 0, max_pos)) run("playback.seek", {{"position", pos}});
        ImGui::TextDisabled("While paused, the frame is re-processed when a setting changes.");
      }
    }
  }

  void draw_settings() {
    if (!ImGui::CollapsingHeader("Settings", ImGuiTreeNodeFlags_DefaultOpen)) return;
    const auto descs = tracker_.settings().descriptors();
    const auto snap = tracker_.settings().snapshot();
    const bool idle = stats_.state == oi::State::Idle || stats_.state == oi::State::Error;

    // Group by the first two parts of the path: "pipeline.pupil", "source.synthetic"…
    std::map<std::string, std::vector<int>> groups;
    for (int i = 0; i < static_cast<int>(descs.size()); ++i) {
      const std::string& p = descs[static_cast<std::size_t>(i)].path;
      const auto dot1 = p.find('.');
      const auto dot2 = p.find('.', dot1 + 1);
      groups[p.substr(0, dot2 == std::string::npos ? dot1 : dot2)].push_back(i);
    }
    for (const auto& [group, items] : groups) {
      if (!ImGui::TreeNodeEx(group.c_str(), group.rfind("pipeline", 0) == 0 ? ImGuiTreeNodeFlags_DefaultOpen : 0)) continue;
      for (int i : items) {
        const oi::ParamDesc& d = descs[static_cast<std::size_t>(i)];
        if (i >= snap->size()) continue;
        ImGui::PushID(d.path.c_str());
        ImGui::BeginDisabled(!d.dynamic && !idle);
        const oi::Value& v = snap->value(i);
        auto& settings = tracker_.settings();
        bool changed = false;
        oi::Value nv = v;
        ImGui::SetNextItemWidth(170);
        switch (d.type) {
          case oi::ParamType::Double: {
            double x = std::get<double>(v);
            if (d.min < d.max) {
              changed = ImGui::SliderScalar(d.label.c_str(), ImGuiDataType_Double, &x, &d.min, &d.max, "%.2f");
            } else {
              changed = ImGui::InputDouble(d.label.c_str(), &x);
            }
            nv = x;
            break;
          }
          case oi::ParamType::Int: {
            int x = static_cast<int>(std::get<std::int64_t>(v));
            if (d.min < d.max) {
              changed = ImGui::SliderInt(d.label.c_str(), &x, static_cast<int>(d.min), static_cast<int>(d.max));
            } else {
              changed = ImGui::InputInt(d.label.c_str(), &x);
            }
            nv = static_cast<std::int64_t>(x);
            break;
          }
          case oi::ParamType::Bool: {
            bool x = std::get<bool>(v);
            changed = ImGui::Checkbox(d.label.c_str(), &x);
            nv = x;
            break;
          }
          case oi::ParamType::Choice: {
            const std::string& cur = std::get<std::string>(v);
            if (ImGui::BeginCombo(d.label.c_str(), cur.c_str())) {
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
            if (ImGui::InputText(d.label.c_str(), buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue)) {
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
          if (!err.empty()) error_ = err;
        }
        if (ImGui::IsItemDeactivated()) settings.end_edit(d.path);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && (!d.help.empty() || !d.units.empty())) {
          ImGui::SetTooltip("%s\n%s%s%s%s", d.path.c_str(), d.help.c_str(), d.units.empty() ? "" : "\nUnits: ",
                            d.units.c_str(), d.dynamic ? "" : "\nChanges only while not tracking.");
        }
        ImGui::PopID();
      }
      ImGui::TreePop();
    }
  }

  void draw_cameras() {
    const auto frames = tracker_.latest_frames();
    const auto sample = tracker_.latest_sample();
    if (frames.empty()) {
      ImGui::TextDisabled("Start tracking to see the cameras.");
      return;
    }
    if (textures_.size() < frames.size()) textures_.resize(frames.size());
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float cell_w = avail.x / static_cast<float>(frames.size()) - 8.0f;
    for (std::size_t c = 0; c < frames.size(); ++c) {
      if (!frames[c]) continue;
      const oi::Frame& f = *frames[c];
      textures_[c].update(f);
      if (c > 0) ImGui::SameLine();
      const float scale = std::min(cell_w / static_cast<float>(f.width()), (avail.y - 24) / static_cast<float>(f.height()));
      const ImVec2 sz(static_cast<float>(f.width()) * scale, static_cast<float>(f.height()) * scale);
      ImGui::BeginGroup();
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      ImGui::Image(static_cast<ImTextureID>(static_cast<intptr_t>(textures_[c].id)), sz);
      // Overlay: the eye whose camera this is.
      if (sample) {
        for (const auto& eye : sample->eyes) {
          if (!eye.tracked || eye.camera != static_cast<int>(c)) continue;
          draw_overlay(p0, scale, f.info().roi, eye);
        }
      }
      ImGui::Text("camera %zu  frame %llu", c, static_cast<unsigned long long>(f.info().frame_number));
      ImGui::EndGroup();
    }
  }

  static void draw_overlay(ImVec2 p0, float scale, const oi::Rect& roi, const oi::EyeResult& eye) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto to_screen = [&](double x, double y) {
      // +0.5: pixel centers are at integer coordinates (spec 9.1).
      return ImVec2(p0.x + static_cast<float>((x - roi.x + 0.5) * scale), p0.y + static_cast<float>((y - roi.y + 0.5) * scale));
    };
    // Glints: yellow circles.
    for (int g = 0; g < eye.glints.count; ++g) {
      const auto& gl = eye.glints.items[static_cast<std::size_t>(g)];
      const float r = std::max(3.0f, static_cast<float>(gl.size * scale * 0.5 + 2.0));
      dl->AddCircle(to_screen(gl.x, gl.y), r, IM_COL32(255, 220, 40, 255), 0, 1.5f);
    }
    const oi::PupilMeasure& m = eye.pupil;
    if (!m.good()) return;
    const ImU32 green = IM_COL32(60, 255, 120, 255);
    const ImU32 red = IM_COL32(255, 80, 80, 255);
    // Radial shape: draw the contour, leaving gaps where the edge wasn't seen.
    for (int i = 0; i < m.angles; ++i) {
      const int j = (i + 1) % m.angles;
      const float ri = m.radii[static_cast<std::size_t>(i)];
      const float rj = m.radii[static_cast<std::size_t>(j)];
      if (std::isnan(ri) || std::isnan(rj)) continue;
      const double ti = m.angle(i);
      const double tj = m.angle(j);
      dl->AddLine(to_screen(m.cx + ri * std::cos(ti), m.cy + ri * std::sin(ti)),
                  to_screen(m.cx + rj * std::cos(tj), m.cy + rj * std::sin(tj)), green, 1.5f);
    }
    for (int i = 0; i < m.angles; ++i) {
      if (!std::isnan(m.radii[static_cast<std::size_t>(i)])) continue;
      const double t = m.angle(i);
      const double r = m.diameter / 2.0;
      dl->AddCircleFilled(to_screen(m.cx + r * std::cos(t), m.cy + r * std::sin(t)), 2.5f, red);
    }
    const ImVec2 c = to_screen(m.cx, m.cy);
    dl->AddLine(ImVec2(c.x - 6, c.y), ImVec2(c.x + 6, c.y), green, 1.5f);
    dl->AddLine(ImVec2(c.x, c.y - 6), ImVec2(c.x, c.y + 6), green, 1.5f);
  }

  void draw_traces() {
    const double t_now = oi::now();
    const double window = 5.0;
    const auto points = tracker_.trace_since(t_now - window, 2000);  // the screen can't show more
    std::vector<double> t, lx, ly, rx, ry, ld, rd;
    for (const auto& p : points) {
      t.push_back(p.t - t_now);
      lx.push_back(p.x[0]);
      ly.push_back(p.y[0]);
      rx.push_back(p.x[1]);
      ry.push_back(p.y[1]);
      ld.push_back(p.d[0]);
      rd.push_back(p.d[1]);
    }
    const int n = static_cast<int>(t.size());
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 plot(avail.x, (avail.y - 8) / 2);
    if (ImPlot::BeginPlot("##position", plot, ImPlotFlags_NoTitle)) {
      ImPlot::SetupAxes("s", "pupil position (px)", 0, ImPlotAxisFlags_AutoFit);
      ImPlot::SetupAxisLimits(ImAxis_X1, -window, 0, ImPlotCond_Always);
      ImPlot::PlotLine("left x", t.data(), lx.data(), n);
      ImPlot::PlotLine("left y", t.data(), ly.data(), n);
      ImPlot::PlotLine("right x", t.data(), rx.data(), n);
      ImPlot::PlotLine("right y", t.data(), ry.data(), n);
      ImPlot::EndPlot();
    }
    if (ImPlot::BeginPlot("##size", plot, ImPlotFlags_NoTitle)) {
      ImPlot::SetupAxes("s", "pupil diameter (px)", 0, ImPlotAxisFlags_AutoFit);
      ImPlot::SetupAxisLimits(ImAxis_X1, -window, 0, ImPlotCond_Always);
      ImPlot::PlotLine("left", t.data(), ld.data(), n);
      ImPlot::PlotLine("right", t.data(), rd.data(), n);
      ImPlot::EndPlot();
    }
  }

  void draw_status() {
    const auto& s = stats_;
    if (ImGui::BeginTable("status", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableNextColumn();
      std::uint64_t grabbed = 0;
      std::uint64_t gaps = 0;
      for (auto g : s.grabbed) grabbed += g;
      for (auto g : s.camera_gaps) gaps += g;
      ImGui::Text("Live %.0f Hz   frames %llu   camera gaps %llu   unpaired %llu", s.live_rate,
                  static_cast<unsigned long long>(grabbed), static_cast<unsigned long long>(gaps),
                  static_cast<unsigned long long>(s.unpaired));
      ImGui::Text("Live skipped %llu   pool %zu / %zu   pool exhausted %llu",
                  static_cast<unsigned long long>(s.live_skipped), s.pool_in_use, s.pool_capacity,
                  static_cast<unsigned long long>(s.pool_exhausted));
      ImGui::Text("Latency  median %.3f ms   p99 %.3f ms   p99.9 %.3f ms   max %.3f ms", s.latency.median * 1e3,
                  s.latency.p99 * 1e3, s.latency.p999 * 1e3, s.latency.max * 1e3);
      ImGui::Text("Pipeline %.3f ms (median, both eyes)", s.process_time_median * 1e3);
      ImGui::Text("%s%s", remote_status_.c_str(),
                  remote_ ? ("   clients " + std::to_string(remote_->clients())).c_str() : "");
      if (s.recording) {
        const double ratio = s.recorder.stored_bytes ? static_cast<double>(s.recorder.raw_bytes) / static_cast<double>(s.recorder.stored_bytes) : 0;
        ImGui::Text("Recorded %llu   dropped %llu   queue %zu (peak %zu of %zu)   compression %.2fx",
                    static_cast<unsigned long long>(s.recorder.framesets_written),
                    static_cast<unsigned long long>(s.recorder.framesets_dropped), s.recorder.queue_depth,
                    s.recorder.queue_peak, s.recorder.queue_capacity, ratio);
      }
      ImGui::TableNextColumn();
      ImGui::TextDisabled("Events");
      const auto events = tracker_.recent_events();
      ImGui::BeginChild("events", ImVec2(0, 0));
      for (auto it = events.rbegin(); it != events.rend() && it - events.rbegin() < 40; ++it) {
        ImGui::Text("%8.3f  %-8s %s", it->time, it->source.c_str(), it->message.c_str());
      }
      ImGui::EndChild();
      ImGui::EndTable();
    }
  }

  oi::Tracker tracker_;
  std::unique_ptr<oi::RemoteServer> remote_;
  std::unique_ptr<oi::LegacyServer> legacy_;
  std::unique_ptr<oi::ShmWriter> shm_;
  std::thread latency_thread_;
  std::mutex latency_mutex_;
  std::atomic<bool> latency_running_{false};
  std::string latency_result_;
  double latency_display_hz_ = 144;
  double latency_added_ms_ = 0;
  std::string remote_status_;
  oi::TrackerStats stats_;
  std::vector<CameraTexture> textures_;
  std::string error_;
  std::string notice_;
  std::string last_recording_;
  char video_left_[512] = {};
  char video_right_[512] = {};
  char recording_folder_[512] = {};
  char session_[128] = {};
  char profile_name_[128] = "My profile";
  char event_[256] = {};
};

void glfw_error(int code, const char* message) { std::fprintf(stderr, "GLFW error %d: %s\n", code, message); }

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

// Usage: openiris2 [--smoke SECONDS] [--videos] [--screenshot FILE.ppm]
//   --smoke       start tracking automatically, quit after SECONDS, print the status (for tests)
//   --videos      with --smoke: use the sample videos instead of synthetic eyes
int main(int argc, char** argv) {
  double smoke = 0;
  bool videos = false;
  std::string screenshot;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--smoke" && i + 1 < argc) smoke = std::atof(argv[++i]);
    else if (a == "--videos") videos = true;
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
  GLFWwindow* window = glfwCreateWindow(1400, 900, "OpenIris 2", nullptr, nullptr);
  if (!window) return 1;
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  ImGui::StyleColorsDark();
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init(glsl);

  int exit_code = 0;
  {
    App app;
    const double t_start = oi::now();
    bool started = false;
    while (!glfwWindowShouldClose(window)) {
      if (smoke > 0) {
        const double t = oi::now() - t_start;
        if (!started && t > 0.3) {
          started = true;
          if (videos) app.command("source.video", {{"files", {std::string(std::getenv("HOME")) + "/Documents/GitHub/OpenIris/sample-videos/JorgeLeft.mp4",
                                                                std::string(std::getenv("HOME")) + "/Documents/GitHub/OpenIris/sample-videos/JorgeRight.mp4"}}});
          app.command("tracking.start");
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
      glClearColor(0.08f, 0.08f, 0.09f, 1.0f);
      glClear(GL_COLOR_BUFFER_BIT);
      ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
      if (!screenshot.empty() && glfwWindowShouldClose(window)) save_screenshot(screenshot, w, h);
      glfwSwapBuffers(window);
    }
    if (smoke > 0) std::printf("%s\n", app.status().dump(2).c_str());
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
