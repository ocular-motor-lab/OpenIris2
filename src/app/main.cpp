// OpenIris 2: the user interface (spec 18, detailed in docs/spec/UI-SPEC.md). Dear ImGui + ImPlot, in the
// same process as the core.
//
// The interface follows the session (UI-SPEC 3):
//   - Setup, only while idle: profile, source, all settings, the latency test.
//   - While tracking, four tabs, in the order a session goes:
//       Cameras: whole frames: which camera shows each eye, and its region, dragged on the image;
//       Eyes: one panel per eye with its subject parameters;
//       Calibrate: the procedures, the models in effect, the gaze over the targets, camera thumbnails;
//       Monitor: trace panels chosen by the profile, detected events, camera thumbnails.
// A top bar (start, record) and a status bar are always there.
//
// Every action goes through the command registry or the settings, so everything done here can be
// done remotely. The UI never blocks the live path: it reads the latest frames and samples.
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numbers>
#include <set>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <implot.h>
#include <nlohmann/json.hpp>
#if defined(OPENIRIS_HAVE_FILE_DIALOG)
#include <nfd.h>
#endif

#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F  // OpenGL 1.2; missing from Windows' gl.h
#endif

#include "openiris/log.hpp"
#include "openiris/eye_region.hpp"
#include "openiris/analysis.hpp"
#include "openiris/app_folders.hpp"
#include "openiris/calibration.hpp"
#include "openiris/clock.hpp"
#include "openiris/dot_grid.hpp"
#include "openiris/engine.hpp"
#include "openiris/eye_model.hpp"
#include "openiris/eye_population.hpp"
#include "openiris/eye_portrait.hpp"
#include "openiris/globe.hpp"
#include "openiris/glint_search.hpp"
#include "openiris/euler.hpp"
#include "openiris/rotated_square.hpp"
#include "openiris/pipeline.hpp"
#include "openiris/latency.hpp"
#include "openiris/local_client.hpp"
#include "openiris/remote_client.hpp"
#include "openiris/component_catalog.hpp"
#include "openiris/plugin_loader.hpp"
#include "openiris/rig.hpp"
#include "openiris/sample_codec.hpp"
#include "openiris/smoothing.hpp"
#include "openiris/tracker.hpp"
#include "openiris/version.hpp"
#include "openiris/video_source.hpp"
#include "ui_kit.hpp"

namespace fs = std::filesystem;
using ui::Icon;
using ui::Tone;
namespace col = ui::color;

namespace {

// ---- Textures ----

/// An RGBA texture uploaded from the CPU.
struct Texture {
  GLuint id = 0;
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;

  void upload(int w, int h) {
    if (!id) {
      glGenTextures(1, &id);
      glBindTexture(GL_TEXTURE_2D, id);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    glBindTexture(GL_TEXTURE_2D, id);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    if (w != width || h != height) {
      width = w;
      height = h;
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    } else {
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    }
  }
  [[nodiscard]] ImTextureID im() const { return static_cast<ImTextureID>(static_cast<intptr_t>(id)); }
  void release() {
    if (id) glDeleteTextures(1, &id);
    id = 0;
  }
};

/// A camera frame as a texture, updated only when the frame changes.
struct CameraTexture : Texture {
  std::uint64_t frame_number = ~0ull;
  std::int64_t position = -2;

  void update(const oi::Frame& f) {
    if (f.info().frame_number == frame_number && f.info().source_position == position && id) return;
    frame_number = f.info().frame_number;
    position = f.info().source_position;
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
    upload(f.width(), f.height());
  }
};

// ---- Helpers ----

/// "min_area", "Min area".
std::string humanize(std::string s) {
  for (char& c : s) {
    if (c == '_' || c == '.') c = ' ';
  }
  if (!s.empty()) s[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

/// A setting's preview, as the component catalog gives it (UI-SPEC 8.2), in words for the help.
/// `definitions`: the engine's output definitions (outputs.describe), for the center's name.
std::string preview_words(const nlohmann::json& p, const nlohmann::json& definitions) {
  // A setting it names, or this one.
  auto name = [](const nlohmann::json& j, const char* key) {
    const std::string path = j.value(key, "");
    if (path.empty()) return std::string("this value");
    std::string n = humanize(path.substr(path.rfind('.') + 1));
    n[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(n[0])));
    return n;
  };
  std::string around = " at the image's center";
  const std::string center = p.value("center", "");
  if (center == oi::kGlintSearchCenter) around = " around where the eye model puts each light's glint (around the pupil when the search isn't by the model)";
  const auto def = std::find_if(definitions.begin(), definitions.end(),
                                [&](const nlohmann::json& d) { return !center.empty() && d.value("id", "") == center; });
  if (def != definitions.end()) {
    around = " around the " + def->value("name", center);
    std::transform(around.begin(), around.end(), around.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  }
  std::string what;
  if (p.contains("tint")) {
    const std::string t = p.value("tint", "");
    what = t == "below"   ? "tints the pixels darker than " + name(p, "level")
           : t == "above" ? "tints the pixels at least as bright as " + name(p, "level")
                          : "tints the pixels within " + name(p, "width") + " of " + name(p, "level");
  } else if (p.contains("circle")) {
    what = "draws a circle with " + name(p["circle"], "setting") + " as its " + p["circle"].value("size", "radius") + around;
  } else if (p.contains("range")) {
    what = "draws the range from " + name(p["range"]["min"], "setting") + " to " + name(p["range"]["max"], "setting") +
           " as circles" + around;
  }
  return what.empty() ? what : "While it changes, the eye's image " + what + ".";
}

/// Where a setting appears in the full list: its section's title, and the prefix the label drops.
/// What the Settings window shows (UI-SPEC 13.1): its tabs, Profiles (the library of profiles) · Active profile (Active) ·
/// Plugins (which are on, PLUGINS-SPEC 21.5) · System (recording too), and the Active profile's views: Rig (the
/// cameras' places and lenses, PLUGINS-SPEC 8.9) and Data pipeline (Processing: sources and every
/// step). Acquiring is the sources' group of settings, shown in the pipeline when the source box is
/// selected; Recording's are in System. Calibrations run in the Calibrate tab.
enum class Tab { Active, Acquiring, Processing, Plugins, Recording, System, Rig, EyeModel, Details, Profiles };
// Settings' tabs (UI-SPEC 13, the PI 2026-12-02): the profiles to choose from, the profile in use with its views (Rig, Eye model,
// Data pipeline, Details: Tab::Rig, Tab::EyeModel, Tab::Processing, Tab::Details), then what belongs to this computer. The
// label "Active profile" is fixed: a profile's name is long, the tab would cut it.
constexpr Tab kShownTabs[] = {Tab::Profiles, Tab::Active, Tab::Plugins, Tab::System};
constexpr const char* kShownTabNames[] = {"Profiles", "Active profile", "Plugins", "System"};

struct Section {
  std::string prefix;
  std::string title;
  std::string description;
  bool component;  // a component's settings: labeled with its steps
  Tab tab;
};
/// The core's sections. A component's settings are shown with its step (its card) or, for a source,
/// in a section titled as the source describes itself (App::section_of): the app names no source.
const std::vector<Section>& core_sections() {
  static const std::vector<Section> list = {
      {"pipeline.", "Pipeline", "", true, Tab::Processing},
      {"analysis.", "Analysis", "", true, Tab::Processing},
      {"rig.", "Rig", "Each camera's lens, mirror and place, the lights and the screen the targets are shown on (Settings, Profile, Rig).", false, Tab::Rig},
      {"calibration.", "Calibration", "", true, Tab::Processing},
      {"eyes.", "Eye regions", "Where each eye is in its camera's image (all 0: automatic). Easiest in the Cameras tab. "
                "Hidden when a step finds the eyes every frame (a webcam's face step).", false, Tab::Acquiring},
      {"source.", "Source", "", true, Tab::Acquiring},
      // First in System (the PI, 2026-11-21): debug mode, a main system setting (PLUGINS-SPEC 10).
      {"debug.", "Debug", "Pictures the steps make of their own workings, in the Debug tab. This computer's: "
                "profiles don't keep it.", false, Tab::System},
      {"recording.", "Recording", "What a recording saves, and where.", false, Tab::Recording},
      {"engine.", "Engine", "Memory and timing of the processing threads.", false, Tab::System},
      {"profiles.", "Profiles", "Where your own profiles are saved.", false, Tab::System},
      {"remote.", "Remote control", "Network and shared-memory access. Changes apply after restarting.", false, Tab::System},
      {"ui.", "Interface", "How this window shows things.", false, Tab::System},
      {"", "Other", "", false, Tab::System},
  };
  return list;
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

/// The app's own preferences (not part of any profile), in the per-user folder.
fs::path preferences_file() {
  const fs::path base = oi::preferences_folder();
  return base.empty() ? fs::path() : base / "preferences.json";
}

oi::Json read_preferences() {
  const fs::path file = preferences_file();
  std::ifstream in(file);
  if (!in) return oi::Json::object();
  oi::Json j = oi::Json::parse(in, nullptr, false);
  return j.is_object() ? j : oi::Json::object();
}

void write_preferences(const oi::Json& j) {
  const fs::path file = preferences_file();
  if (file.empty()) return;
  std::error_code ec;
  fs::create_directories(file.parent_path(), ec);
  std::ofstream out(file);
  if (out) out << j.dump(2) << '\n';
}

/// The extensions of the videos the app opens (without the dot).
const std::vector<std::string> kVideoTypes{"mp4", "avi", "mov", "mkv", "m4v"};

bool is_video_file(const fs::path& p) {
  std::string ext = p.extension().string();
  for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return !ext.empty() && std::find(kVideoTypes.begin(), kVideoTypes.end(), ext.substr(1)) != kVideoTypes.end();
}

/// Whether this build has the system's dialogs to choose a folder or a file (UI-SPEC 9).
#if defined(OPENIRIS_HAVE_FILE_DIALOG)
constexpr bool kHaveFileDialog = true;
#else
constexpr bool kHaveFileDialog = false;
#endif

/// Where a dialog to choose `current` opens: that folder (or the file's folder), or the nearest
/// folder above it that is there; empty: the system's choice.
std::string dialog_start(const std::string& current, bool folder) {
  if (current.empty()) return {};
  std::error_code ec;
  fs::path p(current);
  if (!folder || !fs::is_directory(p, ec)) p = p.parent_path();
  while (!p.empty() && !fs::is_directory(p, ec)) {
    const fs::path up = p.parent_path();
    if (up == p) break;
    p = up;
  }
  return fs::is_directory(p, ec) ? p.string() : std::string();
}

/// Opens the system's dialog to choose a folder, or a file with one of `types` (extensions without
/// the dot; empty: any file), starting near `current`; with `save`, a file to write (it may not be there
/// yet; the dialog asks before it is replaced). Waits for the person: empty when they cancel, or on a
/// build without the dialog.
std::string choose_path(bool folder, const std::string& current, const std::vector<std::string>& types = {},
                        bool save = false) {
#if defined(OPENIRIS_HAVE_FILE_DIALOG)
  static const bool ready = NFD_Init() == NFD_OKAY;  // once, on the interface's thread
  if (!ready) return {};
  const std::string start = dialog_start(current, folder);
  const nfdu8char_t* at = start.empty() ? nullptr : start.c_str();
  nfdu8char_t* out = nullptr;
  nfdresult_t result = NFD_CANCEL;
  if (folder) {
    result = NFD_PickFolderU8(&out, at);
  } else {
    std::string spec;
    for (const auto& t : types) spec += (spec.empty() ? "" : ",") + t;
    const nfdu8filteritem_t filter{"Files", spec.c_str()};
    if (save) {
      const std::string name = fs::path(current).filename().string();
      result = NFD_SaveDialogU8(&out, types.empty() ? nullptr : &filter, types.empty() ? 0 : 1, at, name.empty() ? nullptr : name.c_str());
    } else {
      result = NFD_OpenDialogU8(&out, types.empty() ? nullptr : &filter, types.empty() ? 0 : 1, at);
    }
  }
  std::string chosen;
  if (result == NFD_OKAY && out != nullptr) {
    chosen = out;
    NFD_FreePathU8(out);
  } else if (result == NFD_ERROR) {
    oi::log_warning("app", std::string("the dialog to choose a ") + (folder ? "folder" : "file") + " failed: " + NFD_GetError());
  }
  return chosen;
#else
  (void)folder;
  (void)current;
  (void)types;
  (void)save;
  return {};
#endif
}

const char* eye_name(oi::Eye e) { return e == oi::Eye::Left ? "Left eye" : "Right eye"; }
const char* eye_suffix(oi::Eye e) { return e == oi::Eye::Left ? ".left" : ".right"; }
ImU32 eye_color(oi::Eye e) { return e == oi::Eye::Left ? col::kLeft : col::kRight; }

/// The part of a frame an eye region covers, clipped to the frame (width 0: the whole frame).
oi::Rect visible_region(const oi::Frame& f, const oi::Rect& region) {
  const oi::Rect& roi = f.info().roi;
  if (region.empty()) return roi;
  const oi::Rect shared = oi::intersection(region, roi);
  return shared.empty() ? roi : shared;
}

/// A saccade or blink, as a span on the traces.
struct Span {
  double t0;
  double t1;
  bool blink;
  int eye;  // 0 left, 1 right
};
/// An event from another program, as a tick on the traces.
struct Tick {
  double t;
  std::string text;
};

// ---- The app ----

/// What the source's card offers for the source in use: files to set up, a webcam's notes, or what any source has.
enum class SourceKind { Any, Video, Recording, Webcam };
/// A source as engine.describe lists it: its ID, how it describes itself, and whether it lists its devices (source.devices).
struct SourceEntry {
  std::string id, title, summary;
  bool lists = false;
};
enum class View { Eyes, Cameras, Monitor, Calibrate, Debug };

class App {
 public:
  /// `connect`: "host:port" of an engine elsewhere (ENGINE-SPEC 4); empty: the app runs its own.
  explicit App(const std::string& connect = {}) {
    if (connect.empty()) {
      engine_ = std::make_unique<oi::Engine>();
      tracker_ = &engine_->tracker();
      client_ = std::make_unique<oi::LocalClient>(*engine_);
    } else {
      std::string host;
      std::uint16_t port = 0;
      if (!oi::RemoteClient::parse_address(connect, host, port)) throw std::invalid_argument("not an address: " + connect);
      client_ = std::make_unique<oi::RemoteClient>(host, port);
    }
    session_[0] = 0;  // empty, like the participant: the hint says "session", the default name

    // How the Eyes view orders the eyes (UI-SPEC 5.1). A setting, so a profile can keep it.
    // Declared by the interface, which owns it (settings.declare, ENGINE-SPEC 5.5).
    oi::ParamDesc eye_order;
    eye_order.path = "ui.eye_order";
    eye_order.type = oi::ParamType::Choice;
    eye_order.default_value = std::string("facing the subject");
    eye_order.choices = {"facing the subject", "by name"};
    eye_order.help = "Eyes view: 'facing the subject' shows the right eye on the left of the screen, "
                     "as if looking at the subject; 'by name' shows the left eye on the left.";
    client_->declare(eye_order);
    // What the eye images keep drawing (UI-SPEC 8.2): the steps whose overlay is hidden and the
    // subject parameters whose preview stays drawn, as lists of names.
    oi::ParamDesc hidden;
    hidden.path = "ui.overlays_hidden";
    hidden.type = oi::ParamType::Text;
    hidden.default_value = std::string();
    hidden.help = "Eye images: the overlays that aren't drawn (a step's ID, or its ID, a slash and the name of one of its layers; comma-separated).";
    hidden.internal = true;  // the Overlays button changes it
    client_->declare(hidden);
    oi::ParamDesc pinned;
    pinned.path = "ui.previews_pinned";
    pinned.type = oi::ParamType::Text;
    pinned.default_value = std::string();
    pinned.help = "Eye images: the subject parameters whose preview stays drawn (comma-separated).";
    pinned.internal = true;  // the pins change it
    client_->declare(pinned);
    oi::ParamDesc lines;
    lines.path = "ui.monitor_lines_hidden";
    lines.type = oi::ParamType::Text;
    lines.default_value = std::string();
    lines.help = "Monitor: the lines hidden by clicking them in a panel's key, by name, one a line.";
    lines.internal = true;  // the keys change it
    client_->declare(lines);

    // Remote control (spec 14): the engine opens its channels, localhost only unless the settings
    // say otherwise.
    if (engine_) engine_->start_channels();
  }

  /// The engine is in this process (not --connect).
  [[nodiscard]] bool local() const { return client_->local(); }
  /// A remote engine that can't be reached now: what the window shows is the last state it sent. Controls that
  /// need the engine are disabled and a cover says so (UI-SPEC 3); the client looks for the engine again by itself.
  [[nodiscard]] bool engine_lost() const { return !local() && client_->connection() != oi::Client::Connection::Ready; }

  /// What the engine can do (engine.describe): video files, face tracking, the sample videos. Video
  /// files default to the sample videos, wherever they are. Read once the engine can be reached.
  void read_capabilities() {
    const oi::Json caps = client_->query("engine.describe")->at("capabilities");
    video_files_ = caps.value("video_files", false);
    sources_.clear();
    for (const auto& s : caps.value("sources", oi::Json::array())) {
      const std::string id = s.value("id", "");
      if (id.empty()) continue;
      sources_.push_back({id, s.value("title", id), s.value("summary", ""), s.value("lists", false)});
    }
    camera_types_.clear();
    for (const auto& t : caps.value("camera_types", oi::Json::array())) {
      camera_types_.push_back({t.value("id", ""), t.value("title", ""), t.value("summary", ""), false});
    }
    const auto samples = caps.value("sample_videos", std::vector<std::string>{});
    sample_videos_ = samples;
    capabilities_read_ = true;
    if (!pending_profile_.empty()) load_profile_ui(std::exchange(pending_profile_, std::string()));
  }

  /// The band across the top of a window whose engine is elsewhere: where, and Disconnect. Teal while connected, red
  /// when the engine can't be reached (the colors of no other part of the window).
  void draw_remote_banner(const ImGuiViewport* vp, float h) {
    const bool lost = engine_lost();
    const ImU32 bg = lost ? col::kBad : col::kLines[0];
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x, h));
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, bg);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::Begin("##remote", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    const bool refused = client_->connection() == oi::Client::Connection::Refused;  // came back as another version
    const std::string text = refused ? "The engine on " + client_->address() + " is another version: not connected"
                             : lost  ? "No connection to the engine on " + client_->address() + ": reconnecting…"
                                     : "Remote: this window controls the engine on " + client_->address();
    ImGui::PushFont(ui::fonts().small);
    ImGui::SetCursorPosY((h - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_Text, lost ? col::kText : col::kOnAccent);
    ImGui::TextUnformatted(text.c_str());
    if (ImGui::IsItemHovered()) {
      ui::tooltip("%s", lost ? client_->connection_message().c_str()
                             : "The engine, its cameras and its files are on that computer. Closing this window leaves it running.");
    }
    const char* label = "Disconnect";
    const float bw = ImGui::CalcTextSize(label).x + 24;
    ImGui::SameLine(ImGui::GetWindowWidth() - bw - 8);
    ImGui::SetCursorPosY(3);
    ImGui::PushStyleColor(ImGuiCol_Button, lost ? col::kRecordHover : col::kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, col::kText);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, col::kText);
    ImGui::PushStyleColor(ImGuiCol_Text, col::kOnAccent);
    if (ImGui::Button(label, ImVec2(bw, h - 6))) quit_confirmed_ = true;
    ImGui::PopStyleColor(4);
    if (ImGui::IsItemHovered()) {
      ui::tooltip("Let go of the engine and close this window. Tracking and recording go on there; connect again with --connect %s.",
                  client_->address().c_str());
    }
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::End();
  }

  /// Over the body while the engine can't be reached: what is under it is the last state received, dimmed, and out
  /// of reach.
  void draw_lost_cover(ImVec2 pos, ImVec2 size) {
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.08f, 0.08f, 0.075f, 0.86f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::Begin("##lost", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    const bool refused = client_->connection() == oi::Client::Connection::Refused;
    const std::string title = (refused ? "Not connected to " : "No connection to ") + client_->address();
    const char* sub = refused ? "What is shown is the last state received. The engine came back speaking another protocol, so this window does not talk to it."
                              : "What is shown is the last state received. Looking for the engine again every second; this window carries on by itself when it answers.";
    ImGui::PushFont(ui::fonts().title);
    const ImVec2 ts = ImGui::CalcTextSize(title.c_str());
    ImGui::SetCursorPos(ImVec2((size.x - ts.x) * 0.5f, size.y * 0.4f));
    ImGui::TextUnformatted(title.c_str());
    ImGui::PopFont();
    const float width = std::min(size.x * 0.7f, 640.0f);
    ImGui::SetCursorPos(ImVec2((size.x - width) * 0.5f, size.y * 0.4f + ts.y + 12));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextColored(col::vec(col::kTextDim), "%s", sub);
    const std::string why = client_->connection_message();
    if (!why.empty()) {
      ImGui::SetCursorPosX((size.x - width) * 0.5f);
      ImGui::TextColored(col::vec(col::kTextFaint), "%s", why.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::End();
  }

  /// Until a remote engine has been reached once: where it is, and why it isn't yet.
  void draw_connecting() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->WorkPos);
    ImGui::SetNextWindowSize(vp->WorkSize);
    ImGui::SetNextWindowViewport(vp->ID);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kBackground);
    ImGui::Begin("##connecting", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    // An engine that speaks another protocol is not connected to (ENGINE-SPEC 8): the message says which, plainly.
    const bool refused = client_->connection() == oi::Client::Connection::Refused;
    const std::string title = refused ? std::string("This app and the engine are different versions") : "Connecting to " + client_->address() + "…";
    empty_state(title.c_str(), !refused);
    const std::string why = client_->connection_message();
    if (refused) {
      const float width = std::min(vp->WorkSize.x * 0.7f, 720.0f);
      ImGui::SetCursorPos(ImVec2((vp->WorkSize.x - width) * 0.5f, vp->WorkSize.y * 0.55f));
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", why.c_str());
      ImGui::PopTextWrapPos();
    } else if (!why.empty() && why != "connecting") {
      const ImVec2 ts = ImGui::CalcTextSize(why.c_str());
      ImGui::SetCursorPos(ImVec2((vp->WorkSize.x - ts.x) * 0.5f, vp->WorkSize.y * 0.62f));
      ImGui::TextColored(col::vec(col::kTextDim), "%s", why.c_str());
    }
    ImGui::End();
    ImGui::PopStyleColor();
  }

  /// Loads the profile used last time (UI-SPEC 4), in the background like choosing it by hand,
  /// and from then on remembers the loaded profile.
  void restore_last_profile() {
    remember_profile_ = true;
    const oi::Json prefs = read_preferences();
    // This computer's folders first: the last profile may be in the profiles folder chosen.
    if (prefs.contains("machine") && prefs["machine"].is_object()) {
      for (const auto& [path, value] : prefs["machine"].items()) {
        if (!is_machine_setting(path)) continue;
        if (value.is_string()) set_setting(path, value.get<std::string>());
        if (value.is_boolean()) set_setting(path, value.get<bool>());
      }
    }
    const std::string name = prefs.value("last_profile", std::string());
    remembered_profile_ = name;
    if (name.empty()) return;
    loading_profile_ = name;
    in_background("Loading " + name + "…", [this, name] {
      try {
        const auto problems = load_profile_command(name);
        if (!problems.empty()) notify("Profile loaded, but some settings didn't apply: " + problems[0], true);
      } catch (const std::exception& e) {
        notify("Couldn't load the last profile, \"" + name + "\": " + e.what(), true);
      }
    });
  }

  void draw() {
    client_->poll();  // replies to commands, and fresh state for this frame
    if (!capabilities_read_) {
      // A remote engine not reached yet: nothing to show but that.
      if (client_->connection() != oi::Client::Connection::Ready) {
        draw_connecting();
        return;
      }
      read_capabilities();
    }
    refresh_plugins();
    const bool was_recording = stats_.recording;
    stats_ = client_->status();
    // A run that failed (a camera, a step) waits in the error state with the cameras still held: say why, and stop it, so
    // the cameras are released and the rig and settings can be edited and Start pressed again.
    if (stats_.state != oi::State::Error) {
      failed_run_handled_ = false;
    } else if (!failed_run_handled_ && !busy_) {
      failed_run_handled_ = true;
      notify("Tracking stopped: " + stats_.error + ". " + kAfterFailure, true);
      in_background("Releasing the cameras…", [this] { run("tracking.stop"); });
    }
    // A recording the engine stopped by itself, the disk nearly full: say so, not only in the log.
    if (was_recording && !stats_.recording) {
      for (const auto& ev : client_->recent_events()) {
        if (ev.source == "disk" && ev.time > disk_full_seen_) {
          disk_full_seen_ = ev.time;
          notify(ev.message, true);
        }
      }
    }
    if (!busy_) loading_profile_.clear();
    if (remember_profile_ && !busy_) {
      const std::string current = current_profile();
      if (!current.empty() && current != remembered_profile_) {
        remembered_profile_ = current;
        oi::Json prefs = read_preferences();
        prefs["last_profile"] = current;
        write_preferences(prefs);
      }
    }
    // Each start counts for the profile it started with: the start screen offers the ones used
    // most (UI-SPEC 4). Loading one to look at it doesn't count.
    const bool now_running = running();
    if (now_running && !was_running_ && remember_profile_) {
      const std::string current = current_profile();
      if (!current.empty() && current != "As recorded") {
        oi::Json prefs = read_preferences();
        if (!prefs.contains("profile_starts") || !prefs["profile_starts"].is_object()) prefs["profile_starts"] = oi::Json::object();
        prefs["profile_starts"][current] = prefs["profile_starts"].value(current, 0) + 1;
        write_preferences(prefs);
        profile_starts_ = prefs["profile_starts"];
      }
    }
    was_running_ = now_running;
    // A non-looping run (offline processing) ended: stop, which closes its session.
    if (stats_.finished && running()) {
      const std::string folder = stats_.recording_folder;
      const bool taught = stats_.teaching;
      run("tracking.stop");
      oi::Json cal;
      if (taught) {
        try {
          cal = client_->call("calibration.status");
        } catch (const std::exception&) {
        }
      }
      if (taught && cal.value("fixations", false) && cal.value("active", false)) {
        // The fixations found in a stretch of the file (PLUGINS-SPEC 8.8.3): the file again, paused
        // where the stretch starts, and Calibrate to type in each target.
        const std::int64_t at = cal["window"][0].get<std::int64_t>();
        if (run("tracking.start")) {
          run("playback.pause");
          run("playback.seek", {{"position", at}});
        }
        view_request_ = static_cast<int>(View::Calibrate);
      } else if (taught) {
        // Calibrated on the reference tracker (OMLAB-SPEC 5.1), or on one target over a stretch of
        // the file (SPEC 16.9): what it found; after a stretch, the file again, paused where it starts.
        const oi::Json result = cal.value("result", oi::Json());
        const bool ok = result.is_object() && result.value("ok", false);
        const bool stretch = result.is_object() && result.contains("window");
        std::string on = "the reference tracker";
        if (stretch) {
          on = "frames " + std::to_string(result["window"][0].get<std::int64_t>()) + " to " +
               std::to_string(result["window"][1].get<std::int64_t>());
        }
        notify(std::string(ok ? "Calibrated on " + on + ": " : "Not calibrated: ") +
                   (result.is_object() ? result.value("message", std::string()) : std::string()) +
                   (ok ? ". Reprocess to apply it to every frame." : ""),
               !ok);
        if (stretch && run("tracking.start")) {
          run("playback.pause");
          run("playback.seek", {{"position", result["window"][0].get<std::int64_t>()}});
        }
      } else {
        notify(folder.empty() ? "Finished: every frame processed." : "Reprocessed. The new session is in " + folder);
        if (resume_at_ >= 0) {
          // Reprocessed from the playback bar (SPEC 16.9): the file again, paused where it was.
          const std::int64_t at = resume_at_;
          resume_at_ = -1;
          if (run("tracking.start")) {
            run("playback.pause");
            run("playback.seek", {{"position", at}});
          }
        }
      }
      if (!folder.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", folder.c_str());
    }
    // Recording timer and the folder to play back afterwards.
    if (stats_.recording && !was_recording_) last_recording_ = stats_.recording_folder;
    if (!stats_.recording && was_recording_ && !last_recording_.empty()) {
      std::snprintf(recording_folder_, sizeof recording_folder_, "%s", last_recording_.c_str());
      notify("Recording saved in " + last_recording_);
    }
    was_recording_ = stats_.recording;
    if (stats_.source != last_source_) {
      last_source_ = stats_.source;
      source_choice_ = kind_of(stats_.source);
    }
    // A recording opened (here, by a drop, or a script): its folder in the source's card.
    if (stats_.playback_name != last_playback_) {
      last_playback_ = stats_.playback_name;
      if (!stats_.playback.empty() && stats_.playback != oi::kVideoSource) {
        const auto source = client_->query("source.describe");
        if (source->contains("playback") && (*source)["playback"].is_object()) {
          const std::string folder = (*source)["playback"].value("folder", std::string());
          if (!folder.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", folder.c_str());
        }
      }
    }
    // Starting tracking opens Eyes (UI-SPEC 3; the PI, 2026-11-30: the cameras' view is rarely needed).
    const bool tracking_now = !idle();
    if (tracking_now && !was_tracking_ && view_request_ < 0) view_ = forced_view_ >= 0 ? static_cast<View>(forced_view_) : View::Eyes;
    if (view_request_ >= 0) {
      view_ = static_cast<View>(view_request_);
      view_request_ = -1;
    }
    // Tracking over (stopped, or it never started): no camera procedure stays open for a view that isn't there.
    if (!tracking_now && (cams_.open || grid_cal_.open)) close_camera_tool();
    // The Rig's tools live in Settings: closed with it. Nothing stays half open for a view that isn't there.
    if (!show_settings_ && (grid_cal_.open || (cams_.open && !iris_popup_))) close_camera_tool();
    if (!show_settings_ && !cams_.open && !grid_cal_.open) cams_from_calibrate_ = false;
    was_tracking_ = tracking_now;
    if (forced_view_ >= 0 && tracking_now && !forced_applied_) {
      view_ = static_cast<View>(forced_view_);
      forced_applied_ = true;
    }
    handle_shortcuts();
    draw_quit_dialog();
    draw_record_confirm();
    draw_reprocess_dialog();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // A window on another computer's engine says so in a band across the top (UI-SPEC 3).
    const float banner_h = local() ? 0.0f : 28.0f;
    if (!local()) draw_remote_banner(vp, banner_h);
    const ImVec2 origin(vp->WorkPos.x, vp->WorkPos.y + banner_h);
    const ImVec2 size(vp->WorkSize.x, vp->WorkSize.y - banner_h);
    const float top_h = 60.0f;
    // At least the minimum window size (32), or the bar is taller than its space and, with
    // multi-viewports, pokes out of the main window and becomes a window of its own.
    const float status_h = std::max(30.0f, ImGui::GetStyle().WindowMinSize.y);
    const ImGuiWindowFlags fixed = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(ImVec2(size.x, top_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::SetNextWindowViewport(vp->ID);  // always part of the main window
    ImGui::Begin("##top", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    draw_top_bar(top_h);
    ImGui::End();
    ImGui::PopStyleVar(2);

    ImGui::SetNextWindowPos(ImVec2(origin.x, origin.y + top_h));
    ImGui::SetNextWindowSize(ImVec2(size.x, size.y - top_h - status_h));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));
    ImGui::SetNextWindowViewport(vp->ID);  // always part of the main window
    ImGui::Begin("##body", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    if (idle()) {
      draw_setup();
    } else {
      draw_tracking();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    if (engine_lost()) draw_lost_cover(ImVec2(origin.x, origin.y + top_h), ImVec2(size.x, size.y - top_h - status_h));

    ImGui::SetNextWindowPos(ImVec2(origin.x, origin.y + size.y - status_h));
    ImGui::SetNextWindowSize(ImVec2(size.x, status_h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 0));
    ImGui::SetNextWindowViewport(vp->ID);  // always part of the main window
    ImGui::Begin("##status", nullptr, fixed | ImGuiWindowFlags_NoScrollbar);
    draw_status_bar(status_h);
    ImGui::End();
    ImGui::PopStyleVar(2);

    if (show_details_) draw_details_window();
    if (show_about_) draw_about_window();
    if (show_settings_) draw_settings_window();
    watch_settings_closing();
    open_pending_camera_calibration();
    if (smoke_close_tool_at_ > 0 && ImGui::GetTime() >= smoke_close_tool_at_) {
      smoke_close_tool_at_ = 0;
      close_camera_tool();
    }
    draw_iris_popup();
    if (show_latency_) draw_latency_window();
    poll_log();
    if (show_log_) draw_log_window();
    draw_identify_displays();
    if (running() && target_window_ && stats_.playback.empty()) draw_target_window();  // no subject to show a file
    if (running() && gaze_overlay_) draw_gaze_overlay();
    draw_toasts(ImVec2(origin.x + size.x, origin.y + size.y - status_h));
  }

  /// Files or a folder dropped on the window (used in Setup).
  void on_drop(const std::vector<std::string>& paths) {
    if (!local()) {
      notify("The engine is on " + client_->address() + ": files dropped here are on this computer. Type a path there.", true);
      return;
    }
    if (!idle()) {
      notify("Stop tracking to change the source.", true);
      return;
    }
    std::vector<std::string> videos;
    for (const auto& p : paths) {
      std::error_code ec;
      if (fs::is_directory(p, ec)) {
        std::snprintf(recording_folder_, sizeof recording_folder_, "%s", p.c_str());
        source_choice_ = SourceKind::Recording;
        notify("Recording folder set. Open it to play it back, or Reprocess it.");
        return;
      }
      if (is_video_file(p)) videos.push_back(p);
    }
    if (videos.empty()) {
      notify("Drop video files (.mp4, .avi, .mov) or a recording folder.", true);
      return;
    }
    // One per camera, in camera order (SPEC 16.1): sorted by name, the first for camera 0.
    std::sort(videos.begin(), videos.end());
    const auto views = camera_views_now();
    size_video_paths(views.size());
    for (std::size_t c = 0; c < video_paths_.size(); ++c) {
      std::snprintf(video_paths_[c].data(), video_paths_[c].size(), "%s", c < videos.size() ? videos[c].c_str() : "");
    }
    source_choice_ = SourceKind::Video;
    if (videos.size() == views.size()) {
      notify(views.size() == 1 ? "Video set for the camera." : "Videos set, one per camera, in name order.");
    } else {
      notify("This setup has " + std::to_string(views.size()) + (views.size() == 1 ? " camera" : " cameras") +
                 ": it needs one video per camera (" + std::to_string(videos.size()) + " dropped).",
             true);
    }
  }

  /// What each camera of the source sees, in camera order (source.describe).
  [[nodiscard]] std::vector<std::string> camera_views_now() {
    std::vector<std::string> out;
    const auto source = client_->query("source.describe");
    for (const auto& c : source->at("cameras")) out.push_back(c.value("sees", std::string()));
    return out;
  }

  /// One video path per camera; new ones start as the sample videos, when found.
  void size_video_paths(std::size_t n) {
    const std::size_t had = video_paths_.size();
    video_paths_.resize(n);
    for (std::size_t c = had; c < n; ++c) {
      video_paths_[c] = {};
      if (c < sample_videos_.size()) std::snprintf(video_paths_[c].data(), video_paths_[c].size(), "%s", sample_videos_[c].c_str());
    }
  }

  /// The source as people read it: what plays in place of the cameras, if anything (SPEC 16).
  [[nodiscard]] std::string source_line() const {
    if (stats_.playback == oi::kRecordingSource) return "recording " + stats_.playback_name;
    if (stats_.playback == oi::kVideoSource) return "videos " + stats_.playback_name;
    if (!stats_.playback.empty()) return stats_.playback_title + " " + stats_.playback_name;  // a file a plugin reads
    return source_title(stats_.source);
  }

  /// What plays in place of the cameras, with Reprocess and Back to the cameras (SPEC 16): in
  /// Setup and the source's card. Nothing when the cameras are in use.
  void draw_playback_status() {
    if (stats_.playback.empty()) return;
    const bool recording = stats_.playback == oi::kRecordingSource;
    const bool videos = stats_.playback == oi::kVideoSource;
    ImGui::PushTextWrapPos(0);
    ui::dot_text(col::kAccent, "%s in place of the cameras",
                 (recording ? "The recording " + stats_.playback_name
                  : videos  ? "Videos: " + stats_.playback_name
                            : "The " + stats_.playback_title + " " + stats_.playback_name)
                     .c_str());
    if (!recording && !videos) {
      // A file a plugin reads (SPEC 16.8).
      ui::caption("Its frames, with what the program that made it measured; processed by this profile's steps, with "
                  "this profile's calibration.");
    } else if (recording) {
      const bool own = current_profile() == "As recorded";
      ui::caption("Its frames, eye regions, events and calibration; %s", own ? "processed with its own steps and settings."
                                                                            : "processed by this profile's steps.");
    } else {
      ui::caption("One per camera, processed as if live by this profile.");
    }
    ImGui::PopTextWrapPos();
    if (!local()) return;  // local only (SPEC 16.6)
    const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (ui::icon_button("reproc", Icon::StepForward, "Reprocess", Tone::Neutral, idle() && !busy_, 0, w)) {
      ask_reprocess({{"name", "reprocessed"}}, {}, false);  // what's open
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Track every frame once, from start to end, as fast as possible, into a new session. The original "
                  "is never changed.");
    }
    ImGui::SameLine();
    if (ui::icon_button("backcams", Icon::None, "Back to the cameras", Tone::Ghost, idle() && !busy_, 0, w)) {
      if (run("playback.close")) notify("Back to the cameras.");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("The profile's own source again, with its camera views, eye regions and calibration.");
    }
  }

  // For --smoke and screenshots.
  void command(const std::string& name, const oi::Json& params = oi::Json::object()) { run(name, params); }
  /// --calibrate: the grid of the first calibration in use that has one.
  void start_grid() {
    for (const auto& p : client_->query("calibration.list")->value("calibrations", oi::Json::array())) {
      for (const auto& proc : p.value("procedures", oi::Json::array())) {
        if (proc.value("id", "") == "grid") {
          run("calibration.start", {{"component", p.value("name", "")}, {"procedure", "grid"}});
          return;
        }
      }
    }
  }
  /// --cameras-grid: Settings, Rig's tool with the printed dot grid open at a step.
  /// --cameras-iris popup|rig: the quick popup over Calibrate, or Settings, Rig's tool, by the iris.
  void open_cameras_iris(bool popup) {
    if (popup) {
      iris_popup_ = true;
      cameras_hold();
    } else {
      open_settings(static_cast<int>(Tab::Rig));
      cameras_hold();
    }
  }
  /// --camera-return SECONDS: Calibrate's "Set up the cameras…" with the dot grid's tool open, closed after SECONDS (as Close would).
  void smoke_camera_return(double seconds) {
    view_ = View::Calibrate;
    set_up_cameras_from_calibrate();
    calibrate_cameras("board");
    smoke_close_tool_at_ = ImGui::GetTime() + seconds;
  }
  void open_cameras_grid(int step) {
    grid_close();
    grid_cal_.open = true;
    grid_cal_.step = std::clamp(step, 0, 1);
    open_settings(static_cast<int>(Tab::Rig));
  }
  void load_profile(const std::string& name) {
    if (!capabilities_read_) {
      pending_profile_ = name;  // a remote engine not reached yet: once it is
      return;
    }
    load_profile_ui(name);
  }
  /// The engine has been reached (at once for the app's own).
  [[nodiscard]] bool ready() const { return capabilities_read_; }
  void select_view(int view) {
    view_request_ = view;
    forced_view_ = view;  // screenshots: keep it even when tracking starts later
  }
  /// For screenshots of the Eyes view: show a parameter's preview on one eye, as if in use. A
  /// setting's (base) path, or a preview shorthand ("edge-band"): the first subject setting in use
  /// that declares it.
  void force_preview(const std::string& which) { forced_preview_ = which; }
  /// Every tab's Advanced drawer open, not remembered (--drawer, for screenshots).
  void show_drawers() {
    smoke_screenshot_drawers_ = true;
    for (View v : {View::Eyes, View::Cameras, View::Monitor, View::Calibrate, View::Debug}) drawer_open_[view_key(v)] = true;
    drawers_loaded_ = true;
    other_ways_open_ = true;
  }
  /// The Eye model tab with a part of the drawing lit as if its row were hovered (--eye-part N, an `EyePart`), and its table scrolled to the end
  /// (--eye-scroll), for screenshots.
  void light_eye_part(int part) { eye_forced_part_ = part; }
  void scroll_eye_table() { eye_scroll_ = true; }
  /// The Debug tab with every image open (--debug-open, for screenshots).
  void open_debug_images() { debug_open_all_ = true; }
  void target_window(bool on) { target_window_ = on; }
  void gaze_overlay(bool on) { gaze_overlay_ = on; }
  void show_advanced() { open_settings(static_cast<int>(Tab::Acquiring)); }
  void show_profiles() { open_settings(static_cast<int>(Tab::Profiles)); }
  void show_settings(int tab) { open_settings(tab); }
  /// The window is asked to close (UI-SPEC 7): true if it may. With changes to the profile not
  /// saved, it asks first (Save, Quit without saving, Cancel) and says no for now.
  bool may_quit() {
    if (quit_confirmed_) return true;
    if (unsaved_changes().empty()) return true;
    quit_dialog_ = true;
    return false;
  }
  /// The user chose in the dialog to quit.
  [[nodiscard]] bool quit_now() const { return quit_confirmed_; }
  [[nodiscard]] bool recording() const { return stats_.recording; }
  void show_quit_dialog() { quit_dialog_ = true; }
  /// For screenshots: the Monitor paused, scrolled back `back` seconds and zoomed to `span` seconds (--monitor-pause).
  void pause_monitor(double back, double span) {
    monitor_pause_requested_ = true;
    monitor_scroll_back_ = back;
    monitor_scroll_span_ = span;
  }
  void show_profile_list() { open_profile_list_ = true; }
  void show_play_popup(const std::vector<std::string>& paths = {}, bool videos = false) {
    open_play_popup_ = true;
    play_videos_ = videos ? 1 : 0;
    if (!videos && !paths.empty()) std::snprintf(recording_folder_, sizeof recording_folder_, "%s", paths[0].c_str());
    if (videos) {
      video_paths_.resize(std::max(video_paths_.size(), paths.size()));
      for (std::size_t c = 0; c < paths.size(); ++c) std::snprintf(video_paths_[c].data(), video_paths_[c].size(), "%s", paths[c].c_str());
    }
  }
  void close_settings() { show_settings_ = false; }  // as its close button does (smoke runs)
  void show_main_menu() { open_main_menu_ = true; }
  /// For screenshots: the start screen's New profile, opened.
  void show_new_profile() { open_new_profile_ = true; }
  /// For screenshots: the playback bar's Reprocess, asked.
  void show_reprocess_dialog() { ask_reprocess({{"name", "reprocessed"}}, {}, true); }
  /// Selects a box in the Data pipeline (--step, for screenshots).
  void select_step(const std::string& id) { selected_step_ = id; }
  void open_step_help() { open_step_help_ = true; }
  /// Fills the settings search box (--search, for screenshots).
  void search_settings(const std::string& text) {
    std::snprintf(settings_filter_, sizeof settings_filter_, "%s", text.c_str());
    std::snprintf(all_filter_, sizeof all_filter_, "%s", text.c_str());
    std::snprintf(add_filter_, sizeof add_filter_, "%s", text.c_str());
  }
  /// Settings, Plugins, at a page (--plugin-page, "What's this?", "About this step"): a component ID,
  /// "plugin:<name>" ("plugin:core"), "kind:<kind>" or "about".
  void show_plugin_page(const std::string& page = {}) {
    open_settings(static_cast<int>(Tab::Plugins));
    if (!page.empty()) select_help(page);
  }
  void show_log() { show_log_ = true; }
  /// Details open on its Timing tab (--details, for screenshots).
  void show_details_timing() {
    show_details_ = true;
    select_timing_tab_ = true;
  }
  void show_about() { show_about_ = true; }
  [[nodiscard]] std::string last_error() {
    std::lock_guard lock(error_mutex_);
    return error_;
  }
  [[nodiscard]] oi::Json status() const {
    try {
      return client_->call("status");
    } catch (const std::exception& e) {
      return {{"error", e.what()}};
    }
  }

  void shutdown() {
    if (worker_.joinable()) worker_.join();
    if (latency_thread_.joinable()) latency_thread_.join();
    if (devices_thread_.joinable()) devices_thread_.join();
    if (rig_preview_thread_.joinable()) rig_preview_thread_.join();
    if (play_look_thread_.joinable()) play_look_thread_.join();
    for (auto& t : play_look_.thumbs) t.texture.release();
    for (auto& t : play_look_.stale) t.texture.release();
    if (eye_portrait_thread_.joinable()) eye_portrait_thread_.join();
    grid_close();                      // the cameras with the printed dot grid: a hold running, its images
    client_.reset();                   // waits for a command it's running
    if (engine_) engine_->shutdown();  // the channels close, then tracking stops
    for (auto& t : textures_) t.release();
    for (auto& t : tints_) t.release();
    for (auto& [n, pv] : rig_previews_) pv.texture.release();
    eye_portrait_.texture.release();
    for (auto& [c, im] : placing_.images) im.texture.release();
  }

 private:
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
  /// The subject parameter in use, whose preview the Eyes view draws on its eye's image.
  struct ShownPreview {
    int eye = -1;
    std::string path;  // the setting, with its eye's (and view's) suffix
    int view = -1;     // the view whose setting it is; -1: every view of the eye
  };
  /// A region being dragged in the Cameras view.
  /// An eye region being dragged in the Cameras view.
  struct Drag {
    int eye = -1;  // the eye whose region moves, or -1
    int mode = 0;      // 0 move, 1-4 corners (top-left, top-right, bottom-left, bottom-right)
    ImVec2 mouse0;
    oi::Rect rect0;
    float scale = 1;
    int camera = -1;
    oi::Rect bounds;     // where it must stay
    std::string prefix;  // its settings: prefix + x, y, width, height
  };

  // ---- Commands and notices ----

  [[nodiscard]] bool running() const { return stats_.state == oi::State::Tracking || stats_.state == oi::State::Recording; }
  [[nodiscard]] bool idle() const { return stats_.state == oi::State::Idle || stats_.state == oi::State::Error; }
  /// Whether a setting can't change in the state the engine is in (ParamDesc::live).
  [[nodiscard]] bool setting_locked(const oi::ParamDesc& d) const {
    const oi::Live now = stats_.state == oi::State::Recording ? oi::Live::Recording : idle() ? oi::Live::Idle : oi::Live::Tracking;
    return now > d.live;
  }
  /// Why it can't, for a tooltip; empty when it can.
  [[nodiscard]] std::string lock_note(const oi::ParamDesc& d) const {
    if (!setting_locked(d)) return {};
    return d.live == oi::Live::Idle ? "Read when tracking starts: stop tracking to change it."
                                    : "Can't change while recording: stop recording to change it.";
  }

  // ---- What the engine says, through the client (ENGINE-SPEC 5) ----

  [[nodiscard]] oi::Json pipeline_config() { return client_->query("pipeline.list")->at("in_use"); }
  [[nodiscard]] oi::Json analysis_config() { return client_->query("analysis.list")->at("running"); }
  [[nodiscard]] oi::Json calibration_config() { return client_->query("calibration.list")->at("in_use"); }
  [[nodiscard]] oi::Json calibration_list() { return *client_->query("calibration.list"); }
  /// Where each eye is (PLUGINS-SPEC 8.12, 8.14): where the head model has it (`list`: calibration.list),
  /// else where a typical head's is. `found`: which the head model has.
  [[nodiscard]] oi::EyePlaces eye_places_now(const oi::Json& list, std::array<bool, oi::kEyeCount>* found = nullptr) {
    oi::EyePlaces places = oi::usual_eye_places();
    if (found) *found = {false, false};
    for (const auto& m : list.value("models", oi::Json::array())) {
      if (m.value("id", "") != oi::out::HeadModel::kId || !m.contains("values")) continue;
      for (int e = 0; e < oi::kEyeCount; ++e) {
        const bool f = oi::model_eye_place(m["values"], e, places[static_cast<std::size_t>(e)]);
        if (found) (*found)[static_cast<std::size_t>(e)] = f;
      }
    }
    return places;
  }
  /// Where the eyes are against the screen now, as the sample shown says (PLUGINS-SPEC 8.12, parts 2b
  /// and 4): where the 3D eye model found them (eye_places_now), moved with the head this frame when
  /// their cameras are on the world (oi::eyes_with_head_pose: oi/head/position and orientation), then
  /// by the slip (oi/head/slip, oi::eyes_in_world): moved with the head when it moved, where they were
  /// when the cameras slipped on the head. `found`: which the eye model found.
  [[nodiscard]] oi::EyePlaces eyes_now(const oi::Json& list, std::array<bool, oi::kEyeCount>* found = nullptr) {
    oi::EyePlaces places = eye_places_now(list, found);
    const std::array<bool, oi::kEyeCount> on_world = eyes_on_world();
    const oi::SampleRef sample = client_->display().sample;
    if (!sample) return places;
    const auto position = sample->read<oi::out::HeadPosition>();
    const auto orientation = sample->read<oi::out::HeadOrientation>();
    if (position.good() && orientation.good()) {
      oi::Pose as_found;
      for (const auto& m : list.value("models", oi::Json::array())) {
        if (m.value("id", "") == oi::out::HeadModel::kId && m.contains("values")) as_found = oi::calibrated_head(m["values"]);
      }
      places = oi::eyes_with_head_pose(places, as_found,
                                       {.rotation = orientation->quaternion, .translation = position->position}, on_world);
    }
    const auto m = sample->read<oi::out::HeadSlip>();
    if (!m.good()) return places;
    return oi::eyes_in_world(
        places, {.left_mm = m->left, .up_mm = m->up, .roll_deg = m->roll, .cameras_on_head = oi::cameras_on_head(on_world)});
  }
  /// Which eyes' cameras the rig fixes to the world (`rig.camera<N>.fixed_to`), not to the head.
  [[nodiscard]] std::array<bool, oi::kEyeCount> eyes_on_world() {
    const auto snap = client_->settings()->snapshot();
    const auto mapping = eye_mapping();
    std::array<bool, oi::kEyeCount> on_world{};
    for (std::size_t e = 0; e < on_world.size(); ++e) {
      const int camera = mapping[e].camera;
      on_world[e] = camera >= 0 && !oi::camera_rig(*snap, camera).head_fixed;
    }
    return on_world;
  }
  [[nodiscard]] oi::Json calibration_status() { return *client_->query("calibration.status"); }
  [[nodiscard]] oi::Json source_contract() { return *client_->query("source.describe"); }
  [[nodiscard]] std::vector<std::string> record_outputs() {
    return client_->query("recording.outputs")->at("outputs").get<std::vector<std::string>>();
  }
  [[nodiscard]] std::vector<oi::ProfileInfo> profiles() {
    std::vector<oi::ProfileInfo> out;
    const auto list = client_->query("profile.list");  // held: a command elsewhere may replace it
    for (const auto& p : *list) {
      oi::ProfileInfo info{p.value("name", std::string()), p.value("description", std::string()), p.value("built_in", false), {}};
      for (const auto& n : p.value("needs", oi::Json::array())) info.needs.push_back(n.value("name", ""));
      info.plugin = p.value("plugin", std::string());
      out.push_back(std::move(info));
    }
    return out;
  }
  [[nodiscard]] std::string current_profile() { return client_->query("profile.status")->value("current", std::string()); }
  [[nodiscard]] std::vector<std::string> unsaved_changes() {
    return client_->query("profile.status")->at("unsaved").get<std::vector<std::string>>();
  }
  [[nodiscard]] std::vector<std::string> adjust_parameters() {
    return client_->query("profile.status")->at("adjust").get<std::vector<std::string>>();
  }
  [[nodiscard]] std::vector<std::string> monitor_panels() {
    return client_->query("profile.status")->at("monitor_panels").get<std::vector<std::string>>();
  }
  void set_monitor_panels(const std::vector<std::string>& panels) { run("monitor.panels", {{"panels", panels}}); }
  /// What the eye images draw all the time, saved with the profile (UI-SPEC 8.2): the steps whose
  /// overlay is hidden, the subject parameters whose preview stays drawn.
  /// The names kept in a Text setting, comma-separated (step IDs and setting paths have no commas).
  [[nodiscard]] std::vector<std::string> overlay_list(const char* which) {
    const oi::Value v = value_of(std::string("ui.") + (std::string(which) == "hidden" ? "overlays_hidden" : "previews_pinned"));
    std::vector<std::string> out;
    if (const auto* t = std::get_if<std::string>(&v)) {
      std::stringstream in(*t);
      for (std::string name; std::getline(in, name, ',');) {
        if (!name.empty()) out.push_back(name);
      }
    }
    return out;
  }
  /// The Monitor's hidden lines, by name ("Left eye"), on every panel: ui.monitor_lines_hidden, one a
  /// line (names have commas), saved with the profile.
  [[nodiscard]] std::set<std::string> monitor_hidden_lines() {
    std::set<std::string> out;
    const oi::Value v = value_of("ui.monitor_lines_hidden");
    if (const auto* t = std::get_if<std::string>(&v)) {
      std::stringstream in(*t);
      for (std::string name; std::getline(in, name, '\n');) {
        if (!name.empty()) out.insert(name);
      }
    }
    return out;
  }
  void set_monitor_line_hidden(const std::string& label, bool hide) {
    std::set<std::string> now = monitor_hidden_lines();
    if (hide) now.insert(label);
    else now.erase(label);
    std::string joined;
    for (const auto& n : now) joined += (joined.empty() ? "" : "\n") + n;
    set_setting("ui.monitor_lines_hidden", joined);
  }
  /// What the Overlays list hides or shows for a mark of a step: the step's ID, or its ID and the mark's layer (`<ID>/<layer>`) when it has one.
  [[nodiscard]] static std::string overlay_key(const std::string& step, const oi::Json& mark) {
    const std::string layer = mark.value("layer", "");
    return layer.empty() ? step : step + "/" + layer;
  }
  [[nodiscard]] bool overlay_hidden(const std::string& step) {
    const auto l = overlay_list("hidden");
    return std::find(l.begin(), l.end(), step) != l.end();
  }
  [[nodiscard]] bool preview_pinned(const std::string& base) {
    const auto l = overlay_list("pinned");
    return std::find(l.begin(), l.end(), base) != l.end();
  }
  void set_overlay_choice(const char* which, const std::string& name, bool on) {
    auto l = overlay_list(which);
    l.erase(std::remove(l.begin(), l.end(), name), l.end());
    if (on) l.push_back(name);
    std::string joined;
    for (const auto& n : l) joined += (joined.empty() ? "" : ",") + n;
    set_setting(std::string("ui.") + (std::string(which) == "hidden" ? "overlays_hidden" : "previews_pinned"), joined);
  }
  [[nodiscard]] std::vector<std::string> produced_outputs() {
    return client_->query("outputs.produced")->at("outputs").get<std::vector<std::string>>();
  }
  /// The engine's JSON-RPC channel is open (engine.describe), and how many programs use it (status).
  [[nodiscard]] bool json_rpc_open() {
    const auto engine = client_->query("engine.describe");
    for (const auto& e : engine->at("endpoints")) {
      if (e.value("name", "") == "JSON-RPC (TCP)") return e.value("ok", false);
    }
    return false;
  }
  [[nodiscard]] std::size_t remote_clients() { return client_->query("status")->value("clients", std::size_t{0}); }
  [[nodiscard]] std::size_t record_column_count() { return client_->query("recording.columns")->at("columns").size(); }
  /// The source's cameras (source.describe): name, sensor size, rate.
  [[nodiscard]] std::vector<oi::CameraInfo> cameras() {
    std::vector<oi::CameraInfo> out;
    const auto source = client_->query("source.describe");
    for (const auto& c : source->at("cameras")) {
      oi::CameraInfo info;
      info.name = c.value("name", std::string());
      info.width = c.value("width", 0);
      info.height = c.value("height", 0);
      info.frame_rate = c.value("frame_rate", 0.0);
      out.push_back(std::move(info));
    }
    return out;
  }
  /// What each camera says it applied (source.describe's `report`, PLUGINS-SPEC 8.15), in camera order; none for a
  /// camera that gives no report. A value it can't say is NaN.
  [[nodiscard]] std::vector<std::optional<oi::CameraReport>> camera_reports() {
    std::vector<std::optional<oi::CameraReport>> out;
    const auto source = client_->query("source.describe");
    for (const auto& c : source->at("cameras")) {
      if (!c.contains("report") || !c["report"].is_object()) {
        out.emplace_back();
        continue;
      }
      const auto& j = c["report"];
      auto number = [&](const char* key) { return j.contains(key) && j[key].is_number() ? j[key].get<double>() : oi::kNaN; };
      oi::CameraReport r;
      r.device = j.value("device", std::string());
      r.serial = j.value("serial", std::string());
      r.exposure_ms = number("exposure_ms");
      r.gain_db = number("gain_db");
      r.note = j.value("note", std::string());
      out.push_back(std::move(r));
    }
    return out;
  }
  /// Every view (source.describe): its eye, camera and region; the left eye's first, each eye's in
  /// camera order, as the samples have them (PLUGINS-SPEC 19.4).
  [[nodiscard]] std::vector<oi::EyeRegion> views_list() {
    std::vector<oi::EyeRegion> out;
    const auto source = client_->query("source.describe");
    if (!source->contains("views")) return out;
    for (const auto& e : source->at("views")) {
      oi::EyeRegion r;
      r.eye = e.value("eye", "") == "right" ? oi::Eye::Right : oi::Eye::Left;
      r.both = e.value("eye", "") == "both";
      r.camera = e.value("camera", -1);
      const oi::Json& g = e.at("region");
      r.region = {g.value("x", 0), g.value("y", 0), g.value("width", 0), g.value("height", 0)};
      if (e.contains("corners")) {
        r.corners.set = true;
        r.corners.xy = e["corners"].get<std::array<double, 8>>();
      }
      out.push_back(r);
    }
    return out;
  }
  /// Each eye's first view: its camera and region (camera -1: no camera sees it).
  static std::array<oi::EyeRegion, oi::kEyeCount> first_views(const std::vector<oi::EyeRegion>& views) {
    std::array<oi::EyeRegion, oi::kEyeCount> m{};
    for (const auto& v : views) {
      if (v.both) continue;
      auto& r = m[static_cast<std::size_t>(oi::index(v.eye))];
      if (r.camera < 0) r = v;
    }
    return m;
  }
  [[nodiscard]] std::array<oi::EyeRegion, oi::kEyeCount> eye_mapping() { return first_views(views_list()); }
  /// A Monitor panel (UI-SPEC 6.1) as the engine titles it, from the output definitions (D589): one number of an output, or an output's
  /// numbers together.
  struct PanelInfo {
    std::string id, title, units, help, group;
  };
  [[nodiscard]] static PanelInfo panel_from(const oi::Json& k) {
    return {k.value("id", ""), k.value("title", ""), k.value("units", ""), k.value("help", ""), k.value("group", "")};
  }
  /// The panels the outputs being produced offer.
  [[nodiscard]] std::vector<PanelInfo> panels_offered() {
    std::vector<PanelInfo> out;
    const auto list = client_->query("monitor.panels");
    for (const auto& k : list->value("offered", oi::Json::array())) out.push_back(panel_from(k));
    return out;
  }
  /// A panel in use, by ID, from a `monitor.panels` answer; nothing for one no output defines (a profile from another build).
  [[nodiscard]] static std::optional<PanelInfo> panel_info(const oi::Json& list, const std::string& id) {
    const auto& info = list.value("info", oi::Json::object());
    if (!info.contains(id)) return std::nullopt;
    return panel_from(info.at(id));
  }

  /// A component the engine has: its name and what it does.
  struct ComponentChoice {
    std::string name;
    std::string description;
  };
  /// The stages there are for a list of steps ("frameset" or "eye"), from the engine.
  [[nodiscard]] std::vector<ComponentChoice> stages_for(const std::string& list) {
    std::vector<ComponentChoice> out;
    const auto listing = client_->query("pipeline.list");
    for (const auto& st : listing->value("available", oi::Json::array())) {
      if (st.value("scope", "") == list) out.push_back({st.value("name", std::string()), st.value("description", std::string())});
    }
    return out;
  }

  // ---- Steps (PLUGINS-SPEC 18), as the engine lists them (pipeline.list) ----
  struct StepInput {
    std::string id, name;  // the output ID it reads, and its name
    std::string from;      // the step it comes from; empty: none
    bool required = true;
    std::vector<std::string> candidates;  // the steps that could feed it
  };
  struct StepView {
    std::string id, component, list;  // list: frameset, eye, calibration, analysis
    std::vector<StepInput> inputs;
    /// It reads ahead (PLUGINS-SPEC 23.3): it runs beside the live path, its outputs this late.
    bool reads_ahead = false;
    double lookahead_ms = 0.0, delay_ms = 0.0, past_ms = 0.0;
    double reprocessing_ms = 0.0;  ///< A longer lookahead used only when reprocessing; 0: none.
    /// Its component isn't here (not in this build, or off): kept in its list, not run, and tracking
    /// doesn't start until it's removed or replaced. `why` says so.
    bool missing = false;
    std::string why;
  };
  /// Every step in use, in the order they run.
  [[nodiscard]] std::vector<StepView> steps_in_use() {
    std::vector<StepView> out;
    const auto listing = client_->query("pipeline.list");
    if (!listing || !listing->contains("order") || !listing->contains("steps")) return out;
    const oi::Json& steps = listing->at("steps");
    for (const auto& o : listing->at("order")) {
      const std::string id = o.get<std::string>();
      if (!steps.contains(id)) continue;
      const oi::Json& s = steps.at(id);
      StepView v{id, s.value("component", id), s.value("list", std::string()), {}};
      if (const auto a = s.find("reads_ahead"); a != s.end() && a->is_object()) {
        v.reads_ahead = true;
        v.lookahead_ms = a->value("lookahead_ms", 0.0);
        v.delay_ms = a->value("delay_ms", 0.0);
        v.past_ms = a->value("past_ms", 0.0);
        v.reprocessing_ms = a->value("reprocessing_lookahead_ms", 0.0);
      }
      const oi::Json inputs = s.value("inputs", oi::Json::object());
      for (const auto& [in, info] : inputs.items()) {
        StepInput i;
        i.id = in;
        i.name = info.value("name", in);
        i.from = info.contains("from") && info["from"].is_string() ? info["from"].get<std::string>() : std::string();
        i.required = info.value("required", true);
        for (const auto& c : info.value("candidates", oi::Json::array())) i.candidates.push_back(c.get<std::string>());
        v.inputs.push_back(std::move(i));
      }
      out.push_back(std::move(v));
    }
    // The steps whose components aren't here, after the others of their list.
    for (const auto& m : listing->value("missing", oi::Json::array())) {
      StepView v{m.value("step", std::string()), m.value("component", std::string()), m.value("list", std::string()), {}};
      v.missing = true;
      v.why = m.value("why", std::string());
      out.push_back(std::move(v));
    }
    return out;
  }
  /// The steps of the profile whose components aren't here: tracking can't start until each is
  /// removed or replaced.
  [[nodiscard]] std::vector<StepView> missing_steps() {
    std::vector<StepView> out;
    for (auto& s : steps_in_use()) {
      if (s.missing) out.push_back(std::move(s));
    }
    return out;
  }
  [[nodiscard]] std::vector<StepView> steps_in(const std::string& list) {
    std::vector<StepView> out;
    for (auto& s : steps_in_use()) {
      if (s.list == list) out.push_back(std::move(s));
    }
    return out;
  }
  /// The settings area of a list of steps: "pipeline", "calibration", "analysis".
  static const char* list_area(const std::string& list) {
    return list == "calibration" ? "calibration" : list == "analysis" ? "analysis" : "pipeline";
  }
  /// Where a step's own settings are (PLUGINS-SPEC 25.4): its list's area, then its ID without the core's `oi`
  /// (pipeline.pupil.centroid. for the step oi.pupil.centroid).
  static std::string step_prefix(const StepView& s) { return oi::settings_address(list_area(s.list), s.id); }
  /// A setting as a step has it: the catalog names a component's own settings for a step of the
  /// component's own ID (a second copy, oi.glints.blob-2, has its own).
  static std::string step_path(const StepView& s, const std::string& path) {
    const std::string mine = oi::settings_address(list_area(s.list), s.component);
    return path.rfind(mine, 0) == 0 ? step_prefix(s) + path.substr(mine.size()) : path;
  }
  /// The folder a step's own setting is in, below the step's prefix: "prior" for
  /// calibration.gaze.eye_model.prior.depth; empty for one at the prefix, or not its own.
  static std::string step_folder(const StepView& s, const std::string& path) {
    const std::string own = step_prefix(s);
    if (path.rfind(own, 0) != 0) return {};
    const std::string rest = path.substr(own.size());
    const std::size_t dot = rest.rfind('.');
    return dot == std::string::npos ? std::string() : rest.substr(0, dot);
  }
  /// The folders two or more of a step's settings share: each is shown as a block of its own, under
  /// the step's (what the component says it is: its catalog's setting_folders). A per-eye setting's
  /// two eyes aren't two settings here.
  std::set<std::string> step_folders(const StepView& s, const oi::Json& entry) {
    std::map<std::string, int> held;
    for (const auto& st : entry.value("settings", oi::Json::array())) {
      if (!st.value("per_eye", false)) ++held[step_folder(s, step_path(s, st.value("path", "")))];
    }
    std::set<std::string> out;
    for (const auto& [folder, count] : held) {
      if (!folder.empty() && count >= 2) out.insert(folder);
    }
    return out;
  }
  /// Whether a setting is a step's: its own, or a shared one its component declares.
  bool step_has_setting(const StepView& s, const std::string& path) {
    if (path.rfind(step_prefix(s), 0) == 0) return true;
    const oi::Json* e = catalog_entry(s.component);
    if (!e || !e->contains("settings")) return false;
    for (const auto& st : (*e)["settings"]) {
      const std::string p = step_path(s, st.value("path", ""));
      if (path == p || path.rfind(p + ".", 0) == 0) return true;
    }
    return false;
  }
  bool any_step_has_setting(const std::string& list, const std::string& path) {
    for (const auto& s : steps_in(list)) {
      if (step_has_setting(s, path)) return true;
    }
    return false;
  }
  /// The components of a kind that are on ("calibration", "analysis"…).
  [[nodiscard]] std::vector<ComponentChoice> components_of_kind(const std::string& kind) {
    std::vector<ComponentChoice> out;
    for (const auto& p : catalog()) {
      if (p.value("kind", "") == kind) out.push_back({p.value("id", std::string()), p.value("description", std::string())});
    }
    return out;
  }

  /// Loads a profile (profile.load); returns the settings that couldn't be applied. Throws if it
  /// can't load.
  std::vector<std::string> load_profile_command(const std::string& name) {
    return client_->call("profile.load", {{"name", name}}).at("problems").get<std::vector<std::string>>();
  }

  bool run(const std::string& name, const oi::Json& params = oi::Json::object()) {
    try {
      client_->call(name, params);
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

  bool can(const std::string& command) { return !engine_lost() && client_->available(command); }

  /// calibration.load, with what happened as a notice; `pipeline` "use" to change to the steps the file was made with.
  void load_calibration_file(const std::string& file, const std::string& pipeline = "") {
    try {
      oi::Json params = {{"file", file}};
      if (!pipeline.empty()) params["pipeline"] = pipeline;
      const oi::Json r = client_->call("calibration.load", params);
      notify(r.contains("note") ? "Loaded " + fs::path(file).filename().string() + ", " + r.value("note", "")
                                : "Loaded " + fs::path(file).filename().string() +
                                      (pipeline == "use" ? ", and its steps are in use" : ""));
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
  }

  /// A calibration record to load: as it is when the pipeline can use it; otherwise the person chooses, in the dialog that says what is
  /// missing (PLUGINS-SPEC 8.7, D540).
  void request_calibration_load(const std::string& file) {
    try {
      const oi::Json c = client_->call("calibration.check", {{"file", file}});
      if (c.value("problems", oi::Json::array()).empty()) {
        load_calibration_file(file);
        return;
      }
      calibration_check_ = c;
      open_calibration_steps_ = true;
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
  }

  /// The data folder, where a calibration is saved by default.
  [[nodiscard]] std::string data_folder() const {
    const int i = client_->settings()->index_of("recording.folder");
    if (i < 0) return {};
    const oi::Value v = client_->settings()->snapshot()->value(i);
    return std::holds_alternative<std::string>(v) ? std::get<std::string>(v) : std::string();
  }

  bool can_start() { return can("tracking.start") && !busy_ && missing_steps().empty() && start_refused_text().empty(); }
  /// Why the engine would refuse Start for the profile in use (a video-only profile with no file open), or empty (D617).
  std::string start_refused_text() { return client_->query("profile.status")->value("start_refused", std::string()); }
  /// Why Start is off when a step's component isn't here: "eye_model.manual isn't available…".
  std::string missing_steps_text() {
    const auto missing = missing_steps();
    if (missing.empty()) return {};
    std::string names;
    for (std::size_t i = 0; i < missing.size(); ++i) {
      names += (i == 0 ? "" : i + 1 == missing.size() ? " and " : ", ") + missing[i].id;
    }
    return "Can't start: " + names + (missing.size() == 1 ? " isn't" : " aren't") +
           " available. Edit the profile and remove or replace " + (missing.size() == 1 ? "it" : "them") +
           " in the Data pipeline.";
  }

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

  void set_setting(const std::string& path, const oi::Value& v) {
    client_->set(path, v, [this](const oi::Client::Reply& r) {
      if (!r.ok) notify(r.error, true);
    });
    remember_machine_setting(path, &v);
  }
  /// Where things are on this computer (recording.folder, profiles.folder): profiles don't keep
  /// them, so the app does, in its preferences, for its own engine (not one it connects to, nor in
  /// smoke runs). Restored at start, before the last profile.
  static bool is_machine_setting(const std::string& path) {
    return path == "recording.folder" || path == "profiles.folder" || path == oi::kDebugMode;
  }
  void remember_machine_setting(const std::string& path, const oi::Value* v) {
    if (!remember_profile_ || !local() || !is_machine_setting(path)) return;
    oi::Json prefs = read_preferences();
    if (!prefs.contains("machine") || !prefs["machine"].is_object()) prefs["machine"] = oi::Json::object();
    if (v && std::holds_alternative<std::string>(*v)) {
      prefs["machine"][path] = std::get<std::string>(*v);
    } else if (v && std::holds_alternative<bool>(*v)) {
      prefs["machine"][path] = std::get<bool>(*v);
    } else {
      prefs["machine"].erase(path);  // back to the default
    }
    write_preferences(prefs);
  }
  /// Where recordings go (engine.describe): the folder recording.folder names, as the engine has it.
  std::string recordings_folder() {
    const auto engine = client_->query("engine.describe");
    if (!engine || !engine->contains("folders")) return {};
    return engine->at("folders").value("recordings", std::string());
  }
  /// Opens the recordings folder in Finder or Explorer (the PI, 2026-11-16: "easier to open the data
  /// folder directly"), made first if nothing was recorded yet. On the engine's computer only.
  void open_recordings_folder() {
    const fs::path folder = recordings_folder();
    if (folder.empty() || !local()) return;
    std::error_code ec;
    fs::create_directories(folder, ec);
    open_in_file_manager(folder);
  }

  /// Under the recording settings: a button to open the folder, and when it's synced by a cloud
  /// service or on a USB drive (engine.describe, SPEC 19.1), a warning. Only a warning: the folder
  /// is the person's to choose (recording.folder).
  void draw_recordings_folder() {
    ImGui::Spacing();
    if (local()) {
      if (ui::icon_button("openrecordings", Icon::Folder, "Open recordings folder", Tone::Neutral, !recordings_folder().empty())) {
        open_recordings_folder();
      }
      if (ImGui::IsItemHovered()) ui::tooltip("%s", recordings_folder().c_str());
    }
    const auto engine = client_->query("engine.describe");
    if (!engine || !engine->contains("folders")) return;
    const oi::Json& f = engine->at("folders");
    const std::string service = f.value("recordings_synced_by", "");
    const std::string usb = f.value("recordings_usb_drive", "");
    if (service.empty() && usb.empty()) return;
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    if (!service.empty()) {
      ui::dot_text(col::kWarn,
                   "%s syncs the recordings folder: large recordings get uploaded, and may be removed from this "
                   "computer until they're opened again. Record into a folder it doesn't sync.",
                   service.c_str());
    }
    if (!usb.empty()) {
      ui::dot_text(col::kWarn,
                   "The recordings folder is on a USB drive (%s). With USB cameras at high frame rates, writing to "
                   "it can fall behind and frames are lost: record onto an internal drive for those.",
                   usb.c_str());
    }
    ImGui::PopTextWrapPos();
  }
  /// Back to the profile's value, or the default (settings.reset).
  void reset_setting(const std::string& path) {
    client_->reset(path, [this](const oi::Client::Reply& r) {
      if (!r.ok) notify(r.error, true);
    });
    remember_machine_setting(path, nullptr);
  }

  [[nodiscard]] oi::Value value_of(const std::string& path) {
    const oi::Value* v = client_->settings()->value(path);
    return v ? *v : oi::Value{};
  }
  [[nodiscard]] double number(const std::string& path) {
    const oi::Value v = value_of(path);
    if (const auto* d = std::get_if<double>(&v)) return *d;
    if (const auto* i = std::get_if<std::int64_t>(&v)) return static_cast<double>(*i);
    return 0;
  }

  void load_profile_ui(const std::string& name) {
    try {
      const auto problems = load_profile_command(name);
      const auto listing = client_->call("pipeline.list");
      const auto missing = listing.value("missing", oi::Json::array());
      if (!missing.empty()) {
        std::string names;
        for (const auto& m : missing) names += (names.empty() ? "" : ", ") + m.value("step", std::string());
        notify("Profile loaded: " + name + ". It can't start: " + names + (missing.size() == 1 ? " isn't" : " aren't") +
                   " available (Edit, then remove or replace it in the Data pipeline).",
               true);
      } else if (problems.empty()) {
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

  /// What the source's card offers for a source, by its ID: files to set up (videos, a recording), a webcam's notes, or
  /// what every source has (its settings, and its devices when it lists them).
  [[nodiscard]] static SourceKind kind_of(const std::string& id) {
    if (id == oi::kVideoSource) return SourceKind::Video;
    if (id == oi::kRecordingSource) return SourceKind::Recording;
    if (id == "oi.cameras.webcam") return SourceKind::Webcam;
    return SourceKind::Any;
  }

  /// A source as the engine describes it (engine.describe's `sources`), by its ID; nullptr for one it does not list.
  [[nodiscard]] const SourceEntry* source_entry(const std::string& id) const {
    for (const auto& s : sources_) {
      if (s.id == id) return &s;
    }
    return nullptr;
  }

  /// A source's title, as it describes itself; its ID where the engine lists none.
  [[nodiscard]] std::string source_title(const std::string& id) const {
    const SourceEntry* s = source_entry(id);
    return s != nullptr ? s->title : id;
  }

  /// Where the source in use has its settings (PLUGINS-SPEC 25.4): "source.cameras.webcam.", "source.spinnaker.cameras.".
  [[nodiscard]] std::string source_prefix() const { return oi::settings_address("source", stats_.source); }

  /// Starts tracking in the background (UI-SPEC 4): opening a camera can take seconds (and macOS
  /// may ask for access the first time); the window shows "Starting…" with a spinner meanwhile.
  void start_tracking() {
    if (busy_) return;
    in_background(starting_text(), [this] {
      if (!run("tracking.start")) notify(kAfterFailure, true);  // the engine let the cameras go already
    });
  }

  static constexpr const char* kAfterFailure =
      "The cameras are released. Change the rig (which camera is which, each camera's device) or the settings, then press Start again.";

  /// What Start is doing while the first frames don't show yet.
  std::string starting_text() const {
    if (stats_.source == "oi.cameras.webcam") return "Starting the camera…";
    if (stats_.source == "oi.cameras.samples") return "Loading the sample videos…";
    return "Starting…";
  }

  /// Enter and Space start tracking from the start screen; they never stop it (a key pressed anywhere in the app must not end a
  /// session: the pill stops it).
  void start_from_key() {
    if (!running() && can_start()) start_tracking();
  }

  void toggle_recording() {
    if (can("recording.start")) {
      start_recording();
    } else if (can("recording.stop")) {
      run("recording.stop");
    }
  }

  /// The engine's check of the next recording (recording.check): null if it has none.
  [[nodiscard]] oi::Json recording_check() {
    try {
      const auto q = client_->query("recording.check");
      return q ? *q : oi::Json();
    } catch (const std::exception&) {
      return oi::Json();  // an older engine
    }
  }

  /// Record: at once, unless the disk check says it won't go well (too little space, too slow a
  /// disk), then after asking.
  void start_recording() {
    const oi::Json check = recording_check();
    if (check.is_object() && check.value("level", "ok") == "bad") {
      record_confirm_ = check;
      record_confirm_open_ = true;
      return;
    }
    run("recording.start", {{"name", std::string(session_)}});
  }

  void draw_record_confirm() {
    if (std::exchange(record_confirm_open_, false)) ImGui::OpenPopup("Record anyway?");
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    if (!ImGui::BeginPopupModal("Record anyway?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("This recording may not go well");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    for (const auto& p : record_confirm_.value("problems", oi::Json::array())) {
      ui::dot_text(p.value("level", "warn") == "bad" ? col::kBad : col::kWarn, "%s", p.value("text", "").c_str());
    }
    ImGui::Spacing();
    ui::caption("Recordings go to %s (Settings, System, Recording). A recording stops by itself before the disk is full.",
                record_confirm_.value("folder", "").c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::icon_button("rec-anyway", Icon::Record, "Record anyway", Tone::Danger, can("recording.start"))) {
      run("recording.start", {{"name", std::string(session_)}});
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("rec-cancel", Icon::None, "Cancel", Tone::Ghost) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  /// Next to Record, before recording: what the disk check found, only when something's wrong
  /// (red when the recording won't fit or keep up, amber when it may not). Hover for the details.
  void draw_record_check_chip(float h) {
    const oi::Json check = recording_check();
    if (!check.is_object()) return;
    const std::string level = check.value("level", "ok");
    if (level == "ok") return;
    const oi::Json problems = check.value("problems", oi::Json::array());
    if (problems.empty()) return;
    // The label: the worst problem, in a few words.
    char label[64] = "Disk";
    const oi::Json left = check.value("seconds_left", oi::Json());
    const std::string first = problems[0].value("text", "");
    if (left.is_number() && left.get<double>() < 15 * 60) {
      std::snprintf(label, sizeof label, "%.0f min of disk left", std::floor(left.get<double>() / 60));
    } else if (first.find("writes") != std::string::npos) {
      std::snprintf(label, sizeof label, "Slow disk");
    } else if (!check.value("usb_drive", "").empty()) {
      std::snprintf(label, sizeof label, "USB drive");
    } else if (!check.value("synced_by", "").empty()) {
      std::snprintf(label, sizeof label, "Synced folder");
    }
    // Shorter when the header is narrow, down to the dot alone: never over Rate and Latency, which
    // start where draw_header puts them (two 92 px columns and the 40 px menu from the right).
    char brief[32] = "Disk";
    if (left.is_number() && left.get<double>() < 15 * 60) {
      std::snprintf(brief, sizeof brief, "%.0f min", std::floor(left.get<double>() / 60));
    }
    ImGui::SameLine(0, 14);
    const float limit = ImGui::GetWindowWidth() - 2 * 92.0f - 40 - 16 - 12 - 12;
    const float x = ImGui::GetCursorPosX();
    auto fits = [&](const char* text) { return x + ImGui::GetFontSize() + ImGui::CalcTextSize(text).x <= limit; };
    const char* shown = fits(label) ? label : fits(brief) ? brief : "";
    if (!fits(shown)) return;  // not even the dot
    ImGui::SetCursorPosY((h - ImGui::GetTextLineHeight()) * 0.5f);
    ui::dot_text(level == "bad" ? col::kBad : col::kWarn, "%s", shown);
    if (ImGui::IsItemHovered()) {
      std::string help;
      for (const auto& p : problems) help += "• " + p.value("text", std::string()) + "\n";
      help += "\nRecordings go to " + check.value("folder", std::string()) + " (Settings, System, Recording).";
      ui::tooltip("%s", help.c_str());
    }
  }

  // Keys (UI-SPEC 9): Enter, R, Space, arrows. Nothing for tabs or events.
  void handle_shortcuts() {
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput || ImGui::IsAnyItemActive()) return;
    if (engine_lost()) return;  // nothing to send the keys to
    if (reprocess_dialog_open_ || ImGui::IsPopupOpen("###play_files")) return;  // Enter or Space would act behind the dialog
    // During a calibration the subject may be at the keyboard: only Esc (stop) does anything.
    if (calibration_status().value("active", false)) return;
    // Playback is local only, and reprocessing doesn't scroll (SPEC 16.5, 16.6).
    const bool scrollable = stats_.seekable && running() && local() && !stats_.reprocessing;
    if (ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
      if (scrollable) {
        run(stats_.paused ? "playback.play" : "playback.pause");
      } else if (!(stats_.seekable && running())) {
        start_from_key();
      }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) start_from_key();
    if (ImGui::IsKeyPressed(ImGuiKey_R, false)) toggle_recording();
    // The arrows nudge a selected slider (draw_setting_control); otherwise they step playback. A
    // selection whose slider isn't on screen any more (its tab closed) lapses.
    if (!nudge_path_.empty() && ImGui::GetFrameCount() - nudge_frame_ > 1) select_nudge({});
    if (scrollable && nudge_path_.empty()) {
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) run("playback.step", {{"frames", -1}});
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) run("playback.step", {{"frames", 1}});
    }
  }

  // ---- Top bar (UI-SPEC 7) ----

  /// Play or Process (the start screen): a recording, or one video per camera, in place of the cameras. A dialog with a title bar
  /// and a close button, centered across the window, as wide as what it shows needs; what doesn't fit its height scrolls.
  void draw_play_files_popup() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float top = vp->WorkPos.y + std::min(60.0f, vp->WorkSize.y * 0.08f);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, top), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
    ImGui::SetNextWindowSize(ImVec2(std::min(680.0f, vp->WorkSize.x - 40.0f), 0));
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, std::max(200.0f, vp->WorkPos.y + vp->WorkSize.y - top - 20.0f)));
    bool open = true;
    const std::string title = std::string(play_process_ ? "Process a file" : "Play a file") + "###play_files";
    if (!ImGui::BeginPopupModal(title.c_str(), &open, ImGuiWindowFlags_NoMove)) return;
    if (!open || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
      return;
    }
    ImGui::PushTextWrapPos(0);
    ui::caption("%s", play_process_ ? "Track every frame once, as fast as possible, into a new session."
                                    : "In place of the cameras: pause, scroll, and change settings on the frame shown.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::RadioButton("A recording", &play_videos_, 0);
    ImGui::SameLine(0, 16);
    ImGui::RadioButton("Videos, one per camera", &play_videos_, 1);
    ImGui::Spacing();
    bool ready = false;
    std::vector<std::string> files;
    if (play_videos_ == 0) {
      ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 12);
      ImGui::InputTextWithHint("##folder", "path to a recording folder", recording_folder_, sizeof recording_folder_);
      browse_into("browse", true, recording_folder_, sizeof recording_folder_);
      ui::caption("The last recording is filled in for you.");
      const std::string folder(recording_folder_);
      const oi::Json look = look_at_play_file(folder.empty() ? oi::Json() : oi::Json{{"path", folder}});
      const bool own_steps = !look.is_object() || !look.contains("recording") || look["recording"].value("own_steps", false);
      if (!own_steps) as_recorded_ = false;
      ImGui::BeginDisabled(!own_steps);
      ImGui::Checkbox("With its own steps and settings", &as_recorded_);
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip(own_steps ? "As it was recorded (the profile \"As recorded\"). Off: with this profile's steps and settings. "
                                "Either way its cameras, eye regions, events and calibration come from the recording."
                              : "This file has no steps and settings of its own: it plays with this profile's.");
      }
      draw_play_recording_look(folder, look);
      ready = !folder.empty() && !(look.is_object() && look.contains("problem"));
    } else {
      const auto views = camera_views_now();
      size_video_paths(views.size());
      oi::Json request = oi::Json{{"files", oi::Json::array()}};
      bool any = false;
      for (const auto& v : video_paths_) {
        request["files"].push_back(std::string(v.data()));
        any = any || v[0] != 0;
      }
      const oi::Json look = look_at_play_file(any ? request : oi::Json());
      bool problem = false;
      for (std::size_t c = 0; c < video_paths_.size(); ++c) {
        ImGui::PushID(static_cast<int>(c));
        const std::string& sees = views[c];
        ImGui::Text("Camera %d", static_cast<int>(c));
        ImGui::SameLine(0, 8);
        ui::caption("%s", sees.empty() || sees == "nothing" ? "sees nothing" : ("sees the " + sees).c_str());
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - 12);
        ImGui::InputTextWithHint("##path", "path to its video", video_paths_[c].data(), video_paths_[c].size());
        browse_into("browse", false, video_paths_[c].data(), video_paths_[c].size(), kVideoTypes);
        if (video_paths_[c][0]) files.emplace_back(video_paths_[c].data());
        problem = draw_play_video_look(c, std::string(video_paths_[c].data()), look) || problem;
        ImGui::PopID();
      }
      ready = !files.empty() && files.size() == video_paths_.size() && !problem;
      if (files.size() != video_paths_.size()) ui::caption("One video for each camera of this profile.");
    }
    ImGui::Spacing();
    if (ui::icon_button("go", play_process_ ? Icon::StepForward : Icon::Play, play_process_ ? "Process" : "Play",
                        Tone::Primary, ready, 0, 120)) {
      const std::string folder(recording_folder_);
      if (play_process_) {
        const oi::Json p = play_videos_ == 0 ? oi::Json{{"path", folder}, {"as_recorded", as_recorded_}, {"name", "reprocessed"}}
                                             : oi::Json{{"files", files}, {"name", "reprocessed"}};
        ask_reprocess(p, play_videos_ == 0 ? "the recording in " + fs::path(folder).filename().string() : "the videos", false);
      } else {
        const bool opened = play_videos_ == 0 ? run("playback.open", {{"path", folder}, {"as_recorded", as_recorded_}})
                                              : run("playback.videos", {{"files", files}});
        if (opened) start_tracking();
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost, true, 0, 90)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  /// What the Play dialog knows of `request` (playback.inspect's, null for nothing chosen): the answer once it is back (null until
  /// then), asked for in the background a moment after the path stops changing. Called every frame the dialog is drawn.
  oi::Json look_at_play_file(const oi::Json& request) {
    const std::string key = request.is_null() ? std::string() : request.dump();
    const double now = ImGui::GetTime();
    std::lock_guard lock(play_look_mutex_);
    if (play_look_.fresh) {
      for (auto& t : play_look_.stale) t.texture.release();
      play_look_.stale.clear();
      for (auto& t : play_look_.thumbs) {
        if (t.width <= 0) continue;
        t.texture.rgba.resize(t.gray.size() * 4);
        for (std::size_t i = 0; i < t.gray.size(); ++i) {
          t.texture.rgba[4 * i] = t.texture.rgba[4 * i + 1] = t.texture.rgba[4 * i + 2] = t.gray[i];
          t.texture.rgba[4 * i + 3] = 255;
        }
        t.texture.upload(t.width, t.height);
      }
      play_look_.fresh = false;
    }
    if (key != play_look_.wanted) {
      play_look_.wanted = key;
      play_look_.changed_at = now;
    }
    if (key.empty()) {
      play_look_.fetched.clear();
      play_look_.result = nullptr;
      return nullptr;
    }
    if (play_look_.wanted != play_look_.fetched && !play_look_.busy && now - play_look_.changed_at > 0.3) {
      if (play_look_thread_.joinable()) play_look_thread_.join();
      play_look_.busy = true;
      play_look_thread_ = std::thread([this, key, request] {
        oi::Json result;
        std::vector<PlayThumb> thumbs;
        std::string error;
        try {
          result = client_->call("playback.inspect", request);
          // The pictures leave the answer for textures: a recording's thumbnails, or each video's own.
          auto take = [&](oi::Json& list) {
            for (auto& t : list) {
              PlayThumb th;
              if (t.is_object()) {
                th.gray = oi::base64_decode(t.value("pixels", ""));
                th.width = t.value("width", 0);
                th.height = t.value("height", 0);
                if (th.gray.size() != static_cast<std::size_t>(th.width) * static_cast<std::size_t>(th.height)) th = PlayThumb{};
              }
              thumbs.push_back(std::move(th));
            }
          };
          if (result.contains("thumbnails")) take(result["thumbnails"]);
          if (result.contains("videos")) {
            for (auto& v : result["videos"]) {
              oi::Json one = oi::Json::array();
              if (v.contains("thumbnails") && !v["thumbnails"].empty()) one.push_back(v["thumbnails"][0]);
              else one.push_back(nullptr);
              take(one);
              v.erase("thumbnails");
            }
          }
          result.erase("thumbnails");
        } catch (const std::exception& e) {
          error = e.what();
          result = nullptr;
        }
        std::lock_guard lock(play_look_mutex_);
        // Not released here: this thread has no OpenGL context (a texture is deleted where the window draws).
        for (auto& t : play_look_.thumbs) play_look_.stale.push_back(std::move(t));
        play_look_.thumbs = std::move(thumbs);
        play_look_.result = std::move(result);
        play_look_.error = error;
        play_look_.fetched = key;
        play_look_.fresh = true;
        play_look_.busy = false;
      });
    }
    // What is shown is the answer to what is asked now; while a new one is being read, the dialog says so.
    return play_look_.fetched == play_look_.wanted ? (play_look_.error.empty() ? play_look_.result : oi::Json{{"problem", play_look_.error}})
                                                   : oi::Json();
  }

  /// A thumbnail `width` pixels across (its place kept while there is none), and what it is below it.
  void draw_play_thumb(std::size_t i, float width, const std::string& caption) {
    float h = width * 0.75f;
    const PlayThumb* th = nullptr;
    {
      std::lock_guard lock(play_look_mutex_);
      if (i < play_look_.thumbs.size() && play_look_.thumbs[i].width > 0 && play_look_.thumbs[i].texture.id) th = &play_look_.thumbs[i];
    }
    ImGui::BeginGroup();
    if (th) {
      h = width * static_cast<float>(th->height) / static_cast<float>(th->width);
      ImGui::Image(th->texture.im(), ImVec2(width, h));
    } else {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + width, p.y + h), col::kField, 4.0f);
      ImGui::Dummy(ImVec2(width, h));
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ui::caption("%s", caption.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
  }

  static std::string play_seconds(double s) {
    char buf[48];
    if (s >= 90) std::snprintf(buf, sizeof buf, "%d min %02d s", static_cast<int>(s / 60), static_cast<int>(s) % 60);
    else std::snprintf(buf, sizeof buf, "%.1f s", s);
    return buf;
  }

  static std::string play_camera_text(const oi::Json& c) {
    char buf[96];
    std::snprintf(buf, sizeof buf, "%d × %d px at %g Hz", c.value("width", 0), c.value("height", 0), c.value("frame_rate", 0.0));
    return buf;
  }

  void play_row(const char* label, const std::string& value, ImU32 color = col::kText) {
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ui::caption("%s", label);
    ImGui::TableNextColumn();
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::TextWrapped("%s", value.c_str());
    ImGui::PopStyleColor();
  }

  /// The Play dialog, a recording chosen: a frame of each camera, and what the recording is and holds.
  void draw_play_recording_look(const std::string& folder, const oi::Json& look) {
    if (folder.empty()) return;
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (!look.is_object()) {
      ui::caption("Reading %s…", fs::path(folder).filename().string().c_str());
      return;
    }
    const oi::Json rec = look.contains("recording") ? look["recording"] : oi::Json::object();
    if (look.contains("title") && look["title"].is_string()) {
      ImGui::TextUnformatted(look["title"].get<std::string>().c_str());
      if (rec.contains("name")) {
        ImGui::SameLine(0, 8);
        ui::caption("%s", rec.value("name", "").c_str());
      }
    }
    if (look.contains("problem")) {
      ImGui::PushStyleColor(ImGuiCol_Text, col::kBad);
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(look["problem"].get<std::string>().c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopStyleColor();
      if (!rec.contains("cameras")) return;
    }
    const oi::Json cams = rec.value("cameras", oi::Json::array());
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const std::size_t n = cams.size();
    const float tile = n > 0 ? std::min(110.0f, 230.0f / static_cast<float>(n) - gap) : 0.0f;
    if (n > 0) {
      ImGui::BeginGroup();
      for (std::size_t c = 0; c < n; ++c) {
        if (c) ImGui::SameLine();
        const std::string sees = cams[c].value("sees", "");
        std::string cap = "Camera " + std::to_string(c);
        if (!sees.empty() && sees != "nothing") cap += ": " + sees;
        cap += "\n" + play_camera_text(cams[c]);
        draw_play_thumb(c, tile, cap);
      }
      ImGui::EndGroup();
      ImGui::SameLine(0, 16);
    }
    if (!rec.contains("frames") || !ImGui::BeginTable("##playlook", 2, ImGuiTableFlags_SizingFixedFit)) return;
    ImGui::TableSetupColumn("##k", ImGuiTableColumnFlags_WidthFixed, 84);
    ImGui::TableSetupColumn("##v", ImGuiTableColumnFlags_WidthStretch);
    const std::int64_t frames = rec.value("frames", std::int64_t{0});
    const double rate = n > 0 ? cams[0].value("frame_rate", 0.0) : 0.0;
    std::string length = std::to_string(frames) + " frames";
    if (rate > 0) length += ", " + play_seconds(static_cast<double>(frames) / rate);
    play_row("Length", length);
    if (rec.contains("started")) {
      std::string when = rec["started"].get<std::string>();
      if (when.size() >= 16) when = when.substr(0, 10) + " " + when.substr(11, 5);
      const oi::Json sw = rec.value("software", oi::Json::object());
      if (sw.contains("version")) when += "  ·  " + sw.value("name", "OpenIris 2") + " " + sw.value("version", "");
      play_row("Recorded", when);
    }
    if (rec.contains("profile")) play_row("Profile", rec["profile"].get<std::string>());
    const oi::Json has = rec.value("has", oi::Json::object());
    if (!has.empty()) {
      std::string held;
      auto add = [&](const char* key, const std::string& what) {
        if (has.value(key, false)) held += (held.empty() ? "" : ", ") + what;
      };
      add("samples", "samples");
      const std::int64_t marks = rec.value("marks", std::int64_t{0});
      add("events", marks > 0 ? "events (" + std::to_string(marks) + (marks == 1 ? " mark)" : " marks)") : "events");
      play_row("Holds", held.empty() ? "only the videos: no samples or events" : "the videos, " + held);
    }
    if (rec.contains("calibrated")) {
      std::string models;
      for (const auto& m : rec.value("models", oi::Json::array())) models += (models.empty() ? "" : ", ") + (m.get<std::string>().rfind("oi/", 0) == 0 ? m.get<std::string>().substr(3) : m.get<std::string>());
      play_row("Calibration", rec["calibrated"].get<bool>() ? "calibrated (" + models + ")" : "empty: not calibrated", rec["calibrated"].get<bool>() ? col::kText : col::kTextDim);
    }
    if (rec.value("own_steps", false)) {
      const int steps = rec.value("steps", 0);
      play_row("Steps", std::to_string(steps) + (steps == 1 ? " step" : " steps") + " recorded: it can run with its own steps and settings");
    } else if (rec.contains("name") && !look.contains("problem")) {
      play_row("Steps", "empty: it plays with this profile's steps", col::kTextDim);
    }
    ImGui::EndTable();
  }

  /// The Play dialog, one camera's video chosen: its frame and what the file is. True when it can't play.
  bool draw_play_video_look(std::size_t c, const std::string& path, const oi::Json& look) {
    if (path.empty()) return false;
    if (!look.is_object() || !look.contains("videos") || c >= look["videos"].size()) {
      ui::caption("Reading…");
      return false;
    }
    const oi::Json& v = look["videos"][c];
    if (v.contains("problem")) {
      ImGui::PushStyleColor(ImGuiCol_Text, col::kBad);
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(v["problem"].get<std::string>().c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopStyleColor();
      return true;
    }
    draw_play_thumb(c, 96, "");
    ImGui::SameLine();
    ImGui::BeginGroup();
    const oi::Json cam = v.value("camera", oi::Json::object());
    ui::caption("%s", play_camera_text(cam).c_str());
    std::string length = std::to_string(v.value("frames", std::int64_t{0})) + " frames";
    if (v.contains("duration")) length += ", " + play_seconds(v["duration"].get<double>());
    ui::caption("%s", length.c_str());
    if (v.contains("bytes")) ui::caption("%.1f MB", static_cast<double>(v["bytes"].get<std::int64_t>()) / 1e6);
    ImGui::EndGroup();
    return false;
  }

  /// `text` shortened at its end with "…" to fit `width` (whole UTF-8 characters).
  static std::string fit_text(const std::string& text, float width) {
    if (ImGui::CalcTextSize(text.c_str()).x <= width) return text;
    std::string t = text;
    while (!t.empty()) {
      // One whole character off the end: its continuation bytes, then its first byte.
      while (!t.empty() && (static_cast<unsigned char>(t.back()) & 0xC0) == 0x80) t.pop_back();
      if (!t.empty()) t.pop_back();
      while (!t.empty() && t.back() == ' ') t.pop_back();
      const std::string candidate = t + "…";
      if (ImGui::CalcTextSize(candidate.c_str()).x <= width) return candidate;
    }
    return "…";
  }

  void draw_top_bar(float h) {
    const float fh = ImGui::GetFrameHeight();
    const float big = 36.0f;
    const bool lost = engine_lost();
    ImGui::BeginDisabled(lost);  // all but the menu: the engine isn't there to do any of it
    ImGui::SetCursorPosY((h - 22.0f) * 0.5f);
    {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ui::draw_logo(ImGui::GetWindowDrawList(), ImVec2(p.x + 15, p.y + 11), 30);  // the OpenIris logo
      ImGui::Dummy(ImVec2(30, 22));
    }
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - ImGui::GetFontSize() * 18.0f / 15.0f) * 0.5f);
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("OpenIris 2");
    ImGui::PopFont();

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
    if (lost) {
      dot = col::kBad;
      label = "Offline";
      pulsing = false;
    }
    // The pill is the tracking control: while tracking it stops it (idle is the start screen, with its own Start).
    const bool stoppable = running() || state == oi::State::Stopping;
    if (ui::state_pill("statepill", label, dot, stoppable, can("tracking.stop") && state != oi::State::Stopping)) run("tracking.stop");
    if (stoppable && ImGui::IsItemHovered()) ui::tooltip("Stop tracking");
    const float actions_w = 150 + 10 + 150 + 10 + 120 + 6 + 140 + 90;
    const float centered_x = (ImGui::GetWindowWidth() - actions_w) * 0.5f;
    const float center_x = centered_x;
    ImGui::SameLine(center_x);
    ImGui::SetCursorPosY((h - big) * 0.5f);
    draw_calibrate_button(big);
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - big) * 0.5f);
    if (stats_.recording) {
      if (ui::icon_button("recstop", Icon::Stop, "Stop recording", Tone::Danger, can("recording.stop"), big, 150)) {
        run("recording.stop");
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Stop recording (R). Saved in\n%s", stats_.recording_folder.c_str());
    } else {
      if (ui::icon_button("rec", Icon::Record, "Record", Tone::Neutral, can("recording.start"), big, 150)) {
        start_recording();
      }
      // What the disk check found (recording.check), on the button itself: a badge in its corner,
      // red or amber, always in view however narrow the window; the problems when hovered.
      const oi::Json check = recording_check();
      const std::string check_level = check.is_object() ? check.value("level", "ok") : "ok";
      if (!lost && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        std::string tip = running() ? "Record a session (R)" : "Start tracking first, then record (R)";
        if (check_level != "ok") {
          tip += "\n";
          for (const auto& p : check.value("problems", oi::Json::array())) tip += "\n• " + p.value("text", std::string());
        }
        ui::tooltip("%s", tip.c_str());
      }
      const ImVec2 a = ImGui::GetItemRectMin();
      const ImVec2 b = ImGui::GetItemRectMax();
      if (check_level != "ok") {
        const float r = std::round(big * 0.13f);
        const ImVec2 c(b.x - r - 3, a.y + r + 3);
        ImGui::GetWindowDrawList()->AddCircleFilled(c, r + 1.5f, col::kBackground);
        ImGui::GetWindowDrawList()->AddCircleFilled(c, r, check_level == "bad" ? col::kBad : col::kWarn);
      }
      if (can("recording.start")) {
        const float isz = std::round(big * 0.36f);
        const float content = isz + big * 0.25f + ImGui::CalcTextSize("Record").x;
        const float x = a.x + ((b.x - a.x) - content) * 0.5f + isz * 0.5f;
        ui::draw_icon(ImGui::GetWindowDrawList(), Icon::Record, ImVec2(x, (a.y + b.y) * 0.5f), isz, col::kRecord);
      }
    }
    // Who and what is recorded (UI-SPEC 7): the folder is participant_session_time.
    ImGui::SameLine(0, 10);
    ImGui::SetCursorPosY((h - fh) * 0.5f);
    ImGui::BeginDisabled(stats_.recording);
    {
      const oi::Value pv = value_of("recording.participant");
      char participant[128];
      std::snprintf(participant, sizeof participant, "%s",
                    std::holds_alternative<std::string>(pv) ? std::get<std::string>(pv).c_str() : "");
      ImGui::SetNextItemWidth(120);
      if (ImGui::InputTextWithHint("##participant", "participant", participant, sizeof participant)) {
        set_setting("recording.participant", std::string(participant));
      }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Who is recorded, e.g. P012. Starts the recording's folder name, and is saved with it.");
    }
    ImGui::SameLine(0, 6);
    ImGui::SetCursorPosY((h - fh) * 0.5f);
    ImGui::SetNextItemWidth(140);
    ImGui::InputTextWithHint("##session", "session", session_, sizeof session_);
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Name of the next recording, e.g. baseline. The folder is participant_session_date-time.");
    }
    if (!stats_.recording) draw_record_check_chip(h);
    if (stats_.recording) {
      ImGui::SameLine(0, 12);
      ImGui::SetCursorPosY((h - ImGui::GetTextLineHeight()) * 0.5f);
      ImGui::PushFont(ui::fonts().mono);
      ImGui::PushStyleColor(ImGuiCol_Text, col::kRecord);
      // From when the engine started recording, on its clock (ENGINE-SPEC 7.2).
      const double engine_now = client_->now();
      const double started = std::isnan(stats_.recording_started) ? engine_now : stats_.recording_started;
      ImGui::TextUnformatted(format_duration(engine_now - started).c_str());
      ImGui::PopStyleColor();
      ImGui::PopFont();
    }

    char rate[32];
    char lat[32];
    std::snprintf(rate, sizeof rate, running() && !lost ? "%.0f Hz" : "–", stats_.live_rate);
    if (running() && !lost && stats_.latency.count > 0) {
      std::snprintf(lat, sizeof lat, "%.2f ms", stats_.latency.median * 1e3);
    } else {
      std::snprintf(lat, sizeof lat, "–");
    }
    const float col_w = 92;
    const float menu_w = 40;
    ImGui::SameLine(ImGui::GetWindowWidth() - 2 * col_w - menu_w - 16 - 12);
    metric("Rate", rate, col_w, h, "Samples per second published by the live path.");
    ImGui::SameLine(0, 0);
    metric("Latency", lat, col_w, h, "Median time from a frame's arrival to its sample being published.");
    ImGui::EndDisabled();
    if (lost && ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem)) {
      ui::tooltip("No connection to %s: these work again when the engine answers.", client_->address().c_str());
    }
    ImGui::SameLine(0, 12);
    draw_main_menu(h, menu_w);
  }

  void metric(const char* name, const char* value, float w, float h, const char* help) {
    ImGui::BeginGroup();
    // The height as drawn below: the name's line, the spacing less the 6 px pulled up, the value's
    // line (from the fonts themselves, so the value isn't cut off at the bottom of the header).
    const float scale = ImGui::GetIO().FontGlobalScale;
    const float total = ui::fonts().small->FontSize * scale + ImGui::GetStyle().ItemSpacing.y - 6 +
                        ui::fonts().title->FontSize * scale;
    ImGui::SetCursorPosY(std::max(0.0f, (h - total) * 0.5f));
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

  // ---- Setup (UI-SPEC 4) ----

  /// Profiles by who brings them (UI-SPEC 4): this recording's, yours, the core's, then each
  /// plugin's under its title, in that order.
  struct ProfileGroup {
    std::string title;
    std::vector<const oi::ProfileInfo*> items;
  };
  std::vector<ProfileGroup> profile_groups(const std::vector<oi::ProfileInfo>& list) {
    std::vector<ProfileGroup> groups = {{"This recording", {}}, {"Yours", {}}, {"Demo", {}}};
    std::map<std::string, ProfileGroup> by_plugin;  // by title: the order shown
    for (const auto& p : list) {
      if (&p == &list.front() && p.name == "As recorded") groups[0].items.push_back(&p);
      else if (!p.built_in) groups[1].items.push_back(&p);
      else if (p.plugin.empty()) groups[2].items.push_back(&p);
      else {
        const std::string title = plugin_title(p.plugin);
        by_plugin[title].title = title;
        by_plugin[title].items.push_back(&p);
      }
    }
    for (auto& [title, g] : by_plugin) groups.push_back(std::move(g));
    return groups;
  }

  /// The profiles the start screen offers first (UI-SPEC 4): this recording's, the one loaded, then
  /// the most started on this computer (preferences), four at most; each with a note.
  std::vector<std::pair<const oi::ProfileInfo*, std::string>> frequent_profiles(const std::vector<oi::ProfileInfo>& list,
                                                                                const std::string& selected) {
    if (profile_starts_.is_null()) {
      profile_starts_ = read_preferences().value("profile_starts", oi::Json::object());
      if (!profile_starts_.is_object()) profile_starts_ = oi::Json::object();
    }
    std::vector<std::pair<const oi::ProfileInfo*, std::string>> out;
    auto shown = [&](const std::string& name) {
      for (const auto& [p, note] : out) {
        if (p->name == name) return true;
      }
      return false;
    };
    auto starts_of = [&](const std::string& name) { return profile_starts_.value(name, 0); };
    auto starts_note = [&](const std::string& name) {
      const int n = starts_of(name);
      return n == 0 ? std::string() : n == 1 ? std::string("1 start") : std::to_string(n) + " starts";
    };
    if (!list.empty() && list.front().name == "As recorded") out.emplace_back(&list.front(), "this recording");
    for (const auto& p : list) {
      if (p.name == selected && !shown(p.name)) out.emplace_back(&p, busy_ ? "loading…" : "loaded");
    }
    std::vector<const oi::ProfileInfo*> used;
    for (const auto& p : list) {
      if (starts_of(p.name) > 0 && !shown(p.name)) used.push_back(&p);
    }
    std::stable_sort(used.begin(), used.end(), [&](const auto* a, const auto* b) { return starts_of(a->name) > starts_of(b->name); });
    for (const auto* p : used) {
      if (out.size() >= 4) break;
      out.emplace_back(p, starts_note(p->name));
    }
    return out;
  }

  /// The profile list (UI-SPEC 4): closed, the profile in use; open, a search, then all of them by the plugin that brings them,
  /// the one in use marked. The start screen's, and
  /// Settings · Profile's. `smoke_open`: the one --profile-list opens.
  void draw_profile_picker(const char* id, const std::vector<oi::ProfileInfo>& list, const std::string& selected,
                           float width, bool smoke_open) {
    ImGui::SetNextItemWidth(width);
    if (smoke_open && open_profile_list_ && !busy_) {
      // Opened from the command line (smoke runs): the combo's own popup.
      ImGui::PushID(id);
      const ImGuiID popup = ImGui::GetID("##ComboPopup");
      ImGui::PopID();
      ImGui::OpenPopup(popup);
      open_profile_list_ = false;
    }
    const std::string shown_name = selected.empty() ? std::string("Default setup (synthetic eyes)") : selected;
    ImGui::SetNextWindowSizeConstraints(ImVec2(std::max(width, 30 * ImGui::GetFontSize()), 0), ImVec2(FLT_MAX, FLT_MAX));  // the list wider than the closed box: names are long
    if (ImGui::BeginCombo(id, shown_name.c_str(), ImGuiComboFlags_HeightLargest)) {
      // Search: by name or description, as you type (the field has the keys when the list opens).
      if (ImGui::IsWindowAppearing()) {
        profile_search_[0] = 0;
        ImGui::SetKeyboardFocusHere();
      }
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##search", "Search profiles", profile_search_, sizeof profile_search_);
      ImFont* small = ui::fonts().small;
      const float small_px = small->FontSize * ImGui::GetIO().FontGlobalScale;
      // A profile: its name (and what it needs that's off), a note on the right ("12 starts"); what it is, in the help.
      auto row = [&](const oi::ProfileInfo& p, const std::string& note, int section) {
        ImGui::PushID(section);
        ImGui::PushID(p.name.c_str());
        const std::string needs = p.needs.empty() ? std::string() : "  (needs " + needs_text(p.needs) + ")";
        // One line: the name (shorter, with a …, when it doesn't fit; the "(needs …)" kept whole after it) and a note on the right ("12 starts").
        // What the profile is, is in the help on the pointer.
        const bool described = !p.description.empty();
        if (ImGui::Selectable("##profile", p.name == selected) && p.name != selected) choose_profile(p);
        if (p.name == selected && ImGui::IsWindowAppearing()) ImGui::SetScrollHereY(0.5f);  // opens at the one in use
        const ImVec2 r1 = ImGui::GetItemRectMax(), r0 = ImGui::GetItemRectMin();
        const float note_w = note.empty() ? 0.0f : small->CalcTextSizeA(small_px, FLT_MAX, 0, note.c_str()).x + 12;
        std::string name = p.name;
        const float name_room = r1.x - r0.x - 2 * ImGui::GetStyle().FramePadding.x - ImGui::CalcTextSize(needs.c_str()).x - note_w;
        const bool cut = ImGui::CalcTextSize(name.c_str()).x > name_room;
        if (cut) {
          while (!name.empty() && ImGui::CalcTextSize((name + "…").c_str()).x > name_room) {
            while (!name.empty() && (static_cast<unsigned char>(name.back()) & 0xC0) == 0x80) name.pop_back();
            if (!name.empty()) name.pop_back();
          }
          name += "…";
        }
        if (ImGui::IsItemHovered() && (described || cut)) {
          ui::tooltip("%s", (cut ? p.name + (described ? "\n" + p.description : std::string()) : p.description).c_str());
        }
        // Centered in the row: its rectangle reaches half the spacing past the text, above as below.
        const float text_y = (r0.y + r1.y - ImGui::GetTextLineHeight()) * 0.5f;
        ImGui::GetWindowDrawList()->AddText(ImVec2(r0.x + ImGui::GetStyle().FramePadding.x, text_y), col::kText, (name + needs).c_str());
        if (!note.empty()) {
          const float w = small->CalcTextSizeA(small_px, FLT_MAX, 0, note.c_str()).x;
          ImGui::GetWindowDrawList()->AddText(small, small_px, ImVec2(r1.x - w - 6, (r0.y + r1.y - small_px) * 0.5f), col::kTextFaint, note.c_str());
        }
        ImGui::PopID();
        ImGui::PopID();
      };
      auto groups = [&](int section, bool first) {
        int n = 0;
        for (const auto& g : profile_groups(list)) {
          bool header = false;
          for (const oi::ProfileInfo* p : g.items) {
            if (!profile_matches(*p, profile_search_)) continue;
            if (!header) {
              ui::group_header(g.title.c_str(), first);
              header = true;
              first = false;
            }
            ++n;
            row(*p, "", section);
          }
        }
        return n;
      };
      // One list, by the plugin that brings each profile; the one in use (the last one used) is marked and the list opens at it.
      if (groups(2, true) == 0) ui::caption("No profile matches \"%s\".", profile_search_);
      ImGui::EndCombo();
    }
  }

  /// New profile (UI-SPEC 4): from scratch, a name and a camera type (PLUGINS-SPEC 8.15): the profile has that type with the rig it
  /// gives when it is chosen, no steps and every other setting at its default, nothing of the profile in use; then Settings on its Data
  /// pipeline, to add the steps.
  void draw_new_profile_popup(const std::vector<oi::ProfileInfo>& list) {
    if (!ImGui::BeginPopup("New profile")) return;
    ImGui::TextUnformatted("New profile");
    ui::caption("%s", "An empty profile: the camera type with the cameras and lights it gives when it is chosen, no steps (add them in the "
                      "Data pipeline). To start from a rig you have, copy its profile.");
    ImGui::SetNextItemWidth(320);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputText("##name", profile_name_, sizeof profile_name_, ImGuiInputTextFlags_EnterReturnsTrue);
    bool taken = false;
    for (const auto& p : list) taken = taken || p.name == profile_name_;
    if (taken) ui::caption("A profile has that name.");
    ImGui::Spacing();
    ImGui::TextUnformatted("Camera type");
    new_profile_type_ = std::clamp(new_profile_type_, 0, std::max(0, static_cast<int>(camera_types_.size()) - 1));
    for (std::size_t i = 0; i < camera_types_.size(); ++i) {
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::RadioButton(camera_types_[i].title.c_str(), new_profile_type_ == static_cast<int>(i))) new_profile_type_ = static_cast<int>(i);
      if (!camera_types_[i].summary.empty()) {
        ImGui::SameLine(0, 10);
        ui::caption("%s", camera_types_[i].summary.c_str());
      }
      ImGui::PopID();
    }
    const bool ok = profile_name_[0] != 0 && !taken && !camera_types_.empty();
    ImGui::Spacing();
    if (ui::icon_button("create", Icon::None, "Create", Tone::Primary, ok) || (enter && ok)) {
      const std::string name = profile_name_;
      if (run("profile.new", {{"name", name}, {"type", camera_types_[static_cast<std::size_t>(new_profile_type_)].id}})) {
        notify("Profile created: " + name);
        open_settings(static_cast<int>(Tab::Processing));
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  /// The start screen (UI-SPEC 4): only the profile, then Start. Everything else (source, all
  /// settings) is in the Advanced window; profiles are managed in their own window.
  void draw_setup() {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float w = std::min(520.0f, avail.x - 40);
    ImGui::SetCursorPos(ImVec2((avail.x - w) * 0.5f + ImGui::GetStyle().WindowPadding.x, avail.y * 0.22f));
    ImGui::BeginChild("##start", ImVec2(w, 0), ImGuiChildFlags_AutoResizeY);
    ui::begin_card("profile");
    ImGui::PushFont(ui::fonts().large);
    ImGui::TextUnformatted("Choose a profile");
    ImGui::PopFont();
    ImGui::Spacing();
    const auto list = profiles();
    const std::string current = current_profile();
    const std::string selected = !loading_profile_.empty() ? loading_profile_ : current;
    ImGui::BeginDisabled(busy_);
    // One list (UI-SPEC 4, the PI 2026-11-15), and beside it one button, …, which opens Settings on the profile's Rig (the PI, 2026-11-29: New, Copy
    // and Edit are there, not three buttons here).
    const float more_w = ImGui::GetFrameHeight() + 8;
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    draw_profile_picker("##profiles", list, selected, ImGui::GetContentRegionAvail().x - more_w - gap, true);
    ImGui::SameLine();
    if (ui::icon_button("profilemore", Icon::None, "…", Tone::Neutral, true, 0, more_w)) {
      open_settings(static_cast<int>(Tab::Rig));  // the profile's Rig view first (the PI, 2026-11-30)
    }
    if (ImGui::IsItemHovered()) ui::tooltip("This profile's settings, and a new or a copied profile (Settings)");
    if (std::exchange(open_new_profile_, false)) {
      std::snprintf(profile_name_, sizeof profile_name_, "%s", "My profile");
      ImGui::OpenPopup("New profile");
    }
    draw_new_profile_popup(list);
    draw_profile_needs_popup(list);
    ImGui::EndDisabled();
    for (const auto& p : list) {
      if (p.name == selected && !p.description.empty()) {
        ImGui::Spacing();
        ui::caption("%s", p.description.c_str());
      }
    }
    // What is happening while it opens, or the file played in place of the cameras; not which source the profile has (the PI, 2026-12-01).
    if (busy_) {
      ImGui::Spacing();
      ui::dot_text(col::kWarn, "%s", busy_text().c_str());
    } else if (!stats_.playback.empty()) {
      ImGui::Spacing();
      draw_playback_status();  // a file in place of the cameras: Reprocess, Back to the cameras
    }
    if (const std::string why = missing_steps_text(); !why.empty() && !busy_) {
      ImGui::PushTextWrapPos(0);
      ui::dot_text(col::kBad, "%s", why.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::Spacing();
    if (ui::icon_button("bigstart", Icon::Play, "Start", Tone::Primary, can_start(), 44, ImGui::GetContentRegionAvail().x)) {
      start_tracking();
    }
    // Start is off with the engine's reason when the profile can only play files and none is open (D617).
    if (const std::string why = start_refused_text(); !why.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", why.c_str());
    }
    // The other two ways to begin (SPEC 16): play a recording or videos in place of the cameras,
    // or process one into a new session. Local only.
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    const bool files_ok = local() && stats_.state == oi::State::Idle && !busy_;
    if (ui::icon_button("playfiles", Icon::Folder, "Play", Tone::Neutral, files_ok, 34, half) || open_play_popup_) {
      play_process_ = false;
      open_play_popup_ = false;
      ImGui::OpenPopup("###play_files");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(local() ? "Play a recording, or videos in place of the cameras: pause, scroll, change settings"
                          : "Playback is only on the engine's computer");
    }
    ImGui::SameLine();
    if (ui::icon_button("processfiles", Icon::StepForward, "Process", Tone::Neutral, files_ok, 34, half)) {
      play_process_ = true;
      ImGui::OpenPopup("###play_files");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(local() ? "Track every frame of a recording or videos once, as fast as possible, into a new session"
                          : "Processing is only on the engine's computer");
    }
    draw_play_files_popup();
    ImGui::Spacing();
    ui::end_card();
    ImGui::EndChild();
  }

  /// Profiles (UI-SPEC 4): load, save the current setup, rename, delete. Built-in profiles are
  /// read-only.
  /// Whether a profile matches a search: every word of it, in its name or description, any case.
  static bool profile_matches(const oi::ProfileInfo& p, const std::string& query) {
    auto lower = [](std::string t) {
      for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      return t;
    };
    const std::string text = lower(p.name) + "\n" + lower(p.description);
    std::stringstream words(lower(query));
    for (std::string w; words >> w;) {
      if (text.find(w) == std::string::npos) return false;
    }
    return true;
  }

  /// `text` cut to fit `width` at this font size, with an ellipsis.
  static std::string fit_text(ImFont* font, float size, const std::string& text, float width) {
    if (font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x <= width) return text;
    const char* dots = "…";
    const float dots_w = font->CalcTextSizeA(size, FLT_MAX, 0, dots).x;
    std::size_t lo = 0, hi = text.size();
    while (lo < hi) {  // the longest prefix that fits, on a character boundary
      std::size_t mid = (lo + hi + 1) / 2;
      while (mid > 0 && (static_cast<unsigned char>(text[mid]) & 0xC0) == 0x80) --mid;
      if (mid <= lo) break;
      if (font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str(), text.c_str() + mid).x + dots_w <= width) lo = mid;
      else hi = mid - 1;
    }
    while (lo > 0 && text[lo - 1] == ' ') --lo;
    return text.substr(0, lo) + dots;
  }

  /// A plugin whose title, name, description or components have every word typed.
  static bool plugin_matches(const oi::Json& m, const std::string& query) {
    auto lower = [](std::string t) {
      for (char& ch : t) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      return t;
    };
    std::string text = lower(m.value("title", "") + "\n" + m.value("name", "") + "\n" + m.value("description", ""));
    for (const auto& id : m.value("components", oi::Json::array())) text += "\n" + lower(id.get<std::string>());
    std::stringstream words(lower(query));
    for (std::string w; words >> w;) {
      if (text.find(w) == std::string::npos) return false;
    }
    return true;
  }

  /// Turns a plugin on or off, off the UI thread: turning one on may load a module and its SDK.
  void set_plugin(const std::string& name, bool on) {
    const std::string title = plugin_title(name);
    in_background((on ? "Turning on " : "Turning off ") + title + "…", [this, name, on, title] {
      if (run("plugins.set", {{"name", name}, {"on", on}})) notify(title + (on ? " is on" : " is off"));
    });
  }

  /// Settings, Plugins (PLUGINS-SPEC 21.5): on the left, the core and every plugin found, shipped
  /// with OpenIris 2 or added on this computer, each with a switch; on the right, the page of what
  /// is chosen: a plugin's (what it is, whether it loaded and from where, its components by kind), a
  /// component's, a kind's, or the overview. A change takes effect at once, not while tracking; one
  /// the profile uses can't be turned off. help_selected_: a component's ID, "plugin:<name>" (or
  /// "plugin:core"), "kind:<kind>" or "about".
  void draw_plugins_tab(bool can_change) {
    if (help_selected_.empty()) help_selected_ = "about";
    const oi::Json modules = plugin_modules();  // a copy: a switch below may read them again
    const float avail = ImGui::GetContentRegionAvail().x;
    const std::string on_group = selected_group();
    // Wide enough, a plugin's components get a column of their own between the list and the page.
    const bool three = !on_group.empty() && avail >= 900;
    const float list_w = three ? 240.0f : std::clamp(avail * 0.34f, 250.0f, 340.0f);

    ImGui::BeginChild("##list", ImVec2(list_w, 0), ImGuiChildFlags_FrameStyle);
    const float help_w = ImGui::GetFrameHeight();
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - help_w - 6);
    ImGui::InputTextWithHint("##search", "Search plugins", plugins_search_, sizeof plugins_search_);
    const std::string query = plugins_search_;
    ImGui::SameLine(0, 6);
    ImGui::PushStyleColor(ImGuiCol_Button, help_selected_ == "about" ? col::kAccent : col::kCard);
    ImGui::PushStyleColor(ImGuiCol_Text, help_selected_ == "about" ? col::kPanel : col::kText);
    if (ImGui::Button("?", ImVec2(help_w, help_w))) select_help("about");
    ImGui::PopStyleColor(2);
    if (ImGui::IsItemHovered()) ui::tooltip("%s", "About plugins and components: what they are, and the order frames go through them.");
    int on = 0, total = 0;
    for (const auto& m : modules) {
      if (m.value("status", "") == "skipped") continue;
      ++total;
      on += m.value("on", true) ? 1 : 0;
    }
    ui::caption("%d of %d on", on, total);
    for (int pass = 0; pass < 2; ++pass) {
      ui::group_header(pass == 0 ? "Shipped with OpenIris 2" : "Added on this computer", pass == 0);
      bool any = false, any_at_all = false;
      if (pass == 0) {  // the core: part of what ships, always on
        any_at_all = true;
        oi::Json core = {{"title", "Core"}, {"name", "core"}, {"description", std::string(kCoreLine) + "."}};
        if (plugin_matches(core, query)) {
          any = true;
          ImGui::PushID("core");
          ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2);
          ui::toggle("on", true, false);
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::tooltip("%s", "Always on: the core can't be turned off.");
          ImGui::SameLine(0, 10);
          if (ImGui::Selectable("Core", help_selected_ == "plugin:core" || on_group == "core")) select_help("plugin:core");
          if (ImGui::IsItemHovered()) ui::tooltip("%s.", kCoreLine);
          ImGui::PopID();
        }
      }
      for (const auto& m : modules) {
        if (m.value("shipped", false) != (pass == 0) || m.value("status", "") == "skipped") continue;
        any_at_all = true;
        if (!plugin_matches(m, query)) continue;
        any = true;
        draw_plugin_row(m, can_change, on_group);
      }
      if (!any) {
        ui::caption("%s", any_at_all ? "None matches."
                          : pass == 0 ? "None."
                                      : "None. A plugin put in the user's plugins folder is listed here, on.");
      }
    }
    ImGui::EndChild();
    ImGui::SameLine(0, 16);
    if (three) {
      ImGui::BeginChild("##components", ImVec2(300, 0), ImGuiChildFlags_FrameStyle);
      draw_group_components(on_group, false);
      ImGui::EndChild();
      ImGui::SameLine(0, 16);
    }

    ImGui::BeginChild("##detail", ImVec2(0, 0));
    if (help_scroll_top_) {
      ImGui::SetScrollY(0);
      help_scroll_top_ = false;
    }
    if (help_selected_ == "about") {
      draw_help_overview();
    } else if (help_selected_.rfind("plugin:", 0) == 0) {
      if (three) {
        draw_group_header(on_group);
        ImGui::Spacing();
        ui::caption("%s", "Choose a component for its page.");
      } else {
        draw_group_help(on_group);
      }
    } else if (help_selected_.rfind("kind:", 0) == 0) {
      if (const oi::Json* k = kind_entry(help_selected_.substr(5))) draw_kind_help(*k);
    } else if (help_selected_.rfind("profile:", 0) == 0) {
      draw_profile_help(help_selected_.substr(8));
    } else {
      for (const auto& p : component_catalog_) {
        if (p.value("id", "") == help_selected_) draw_component_help(p);
      }
    }
    ImGui::EndChild();
  }

  /// The plugin ("core" for the core's) whose page is open, or that the open component is from; empty
  /// for the overview and a kind.
  std::string selected_group() {
    if (help_selected_.rfind("plugin:", 0) == 0) return help_selected_.substr(7);
    if (help_selected_ == "about" || help_selected_.rfind("kind:", 0) == 0) return {};
    if (help_selected_.rfind("profile:", 0) == 0) {
      for (const auto& p : profiles()) {
        if (p.name == help_selected_.substr(8)) return p.plugin.empty() ? "core" : p.plugin;
      }
      return {};
    }
    for (const auto& p : catalog()) {
      if (p.value("id", "") == help_selected_) return p.value("plugin", "core");
    }
    return {};
  }

  /// A plugin in the list: its switch, its title (click: its page), amber when it can't load.
  void draw_plugin_row(const oi::Json& m, bool can_change, const std::string& on_group) {
    const std::string name = m.value("name", "");
    const std::string title = m.value("title", name);
    const bool is_on = m.value("on", true);
    const std::string status = m.value("status", "");
    const auto in_use = m.value("in_use", std::vector<std::string>{});
    const bool locked = is_on && !in_use.empty();
    ImGui::PushID(name.c_str());
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 2);
    if (ui::toggle("on", is_on, can_change && !locked && !busy_)) set_plugin(name, !is_on);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      std::string uses;
      for (const auto& u : in_use) uses += (uses.empty() ? "" : ", ") + u;
      if (locked) {
        ui::tooltip("The profile uses it: %s. Change those steps to turn it off.", uses.c_str());
      } else if (!can_change) {
        ui::tooltip("%s", "Stop tracking to turn plugins on or off.");
      } else {
        ui::tooltip("%s", is_on ? "On: click to turn it off." : "Off: click to turn it on.");
      }
    }
    ImGui::SameLine(0, 10);
    const bool failed = is_on && (status == "refused" || status == "failed");
    ImGui::PushStyleColor(ImGuiCol_Text, failed ? col::kWarn : is_on ? col::kText : col::kTextDim);
    if (ImGui::Selectable(title.c_str(), help_selected_ == "plugin:" + name || on_group == name)) select_help("plugin:" + name);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
      ui::tooltip("%s", failed ? ("Can't load: " + m.value("reason", "")).c_str() : m.value("description", "").c_str());
    }
    ImGui::PopID();
  }

  // ---- Settings, Rig (PLUGINS-SPEC 8.9, UI-SPEC 4) ----

  struct RigCamera {
    int n = 0;
    std::string name;  // the source's name for it
    std::string sees;  // rig.camera<N>.sees
    oi::CameraRig rig;
  };

  /// The source's cameras' rigs, and what they share, as the settings have them now.
  std::vector<RigCamera> rig_cameras(oi::RigShared& shared) {
    const auto snap = client_->settings()->snapshot();
    std::vector<RigCamera> out;
    const oi::Json described = *client_->query("source.describe");
    const oi::Json cams = described.value("cameras", oi::Json::array());
    // The source's cameras only: a camera of an earlier source keeps its settings, unused.
    const int count = static_cast<int>(cams.size());
    for (int c = 0; c < count && snap->index_of(oi::camera_rig_prefix(c) + "x") >= 0; ++c) {
      RigCamera rc;
      rc.n = c;
      rc.rig = oi::camera_rig(*snap, c);
      rc.name = cams[static_cast<std::size_t>(c)].value("name", "");
      if (const int i = snap->index_of(oi::camera_sees_path(static_cast<int>(c))); i >= 0) {
        if (const auto* t = std::get_if<std::string>(&snap->value(i))) rc.sees = *t;
      }
      out.push_back(std::move(rc));
    }
    shared = oi::rig_shared(*snap);
    return out;
  }

  /// A "?" in a drawing's top right corner (`p0`: the drawing's top left, `width`: its width), its explanation shown only while the
  /// pointer is on it: a long text over the whole drawing was too much.
  static void corner_help(const ImVec2& p0, float width, const char* text) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p0.x + width - 16.0f, p0.y + 16.0f);
    const bool on = ImGui::IsMouseHoveringRect(ImVec2(c.x - 11, c.y - 11), ImVec2(c.x + 11, c.y + 11));
    dl->AddCircle(c, 9.0f, ImGui::GetColorU32(ImGuiCol_TextDisabled, on ? 1.0f : 0.7f), 0, 1.2f);
    const ImVec2 ts = ImGui::CalcTextSize("?");
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), ImGui::GetColorU32(ImGuiCol_TextDisabled, on ? 1.0f : 0.7f), "?");
    if (on) ui::tooltip("%s", text);
  }

  /// The rig in 3D, from in front of the subject: the head and the eyes; each camera with its line
  /// to the eye (dashed through a mirror: its image in the mirror), the cameras green and the lights yellow; the screen the targets are shown on, with each eye's
  /// line of sight to its center. Millimetres, orthographic. Drag to turn it, Ctrl (Cmd) and scroll to zoom, drag
  /// with the right button to move it, double-click to see everything again.
  void draw_rig_3d(const std::vector<RigCamera>& cams, const oi::RigShared& shared, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::SetNextItemAllowOverlap();  // the view buttons over its corner are items after it: they take the pointer
    ImGui::InvisibleButton("##rig3d", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
      rig_yaw_ += io.MouseDelta.x * 0.4f;
      rig_pitch_ = std::clamp(rig_pitch_ + io.MouseDelta.y * 0.4f, -89.0f, 89.0f);
    }
    // The pan, the zoom and the reset are applied below, once the fit is known: the view is an orbit camera, turning about `rig_target_`, the
    // world point at the middle of the drawing, which the pan and the zoom (toward the pointer) move.
    const bool panning = ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Right);
    const bool zooming = ImGui::IsItemHovered() && io.MouseWheel != 0 && io.KeyCtrl;  // Dear ImGui doesn't scroll windows while Ctrl is down
    const bool reset = ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
    corner_help(p0, size.x, "Drag to turn it, Ctrl (Cmd) and scroll to zoom, right-drag to move it, double-click to see it all.\nHead-fixed "
                        "parts move with the head; world-fixed ones stay.\n\nx forward, y left, z up, the axes drawn from the point between the tips "
                        "of the typical eyes' corneas, which the distances and the cameras' and lights' numbers are shown from (kept from the point between the eyes' centers, 13.5 mm behind it); L and R the typical head's eyes; the numbered boxes are the cameras, green (the tab is the image's up, the pyramid what it sees; dashed: "
                        "its image in a mirror: place a camera or a light behind a mirror at its virtual position), the cones the lights, yellow (their axis, and the angle where their intensity is half).\nA camera's yaw + is toward the subject's "
                        "right, pitch + up (yaw 180 faces the subject), roll + clockwise as it sees; a light points the same way.\n\n"
                        "The rig is where each camera is, relative to where an eye usually is, its lens, and the lights: the same for every subject, part of the profile "
                        "(save it to keep a change; a built-in profile, Save as…). The eyes are drawn where they usually are: no subject's sit exactly there. Each eye's "
                        "direction to a target is worked out from here, and the eye model fits where this subject's eye is in its camera, starting from here. To start "
                        "from a rig like another, copy its profile.");
    const double yaw = rig_yaw_ * oi::kRadPerDeg, pitch = rig_pitch_ * oi::kRadPerDeg;
    struct P3 {
      double x, y, z;
    };
    // Head frame: x forward, y right, z down (SPEC 9.2). Seen from in front: the subject's left on the right,
    // and down on the screen.
    auto view = [&](P3 p) {
      const double x1 = p.x * std::cos(yaw) + p.y * std::sin(yaw), y1 = p.x * std::sin(yaw) - p.y * std::cos(yaw);
      const double down = p.z * std::cos(pitch) + x1 * std::sin(pitch);
      return ImVec2(static_cast<float>(y1), static_cast<float>(down));
    };
    const oi::EyePlaces usual = oi::usual_eye_places();  // a typical head's (PLUGINS-SPEC 8.14)
    const P3 left_eye{usual[0].x, usual[0].y, usual[0].z}, right_eye{usual[1].x, usual[1].y, usual[1].z}, middle{0, 0, 0};
    auto origin_of = [&](const RigCamera& c) {
      if (c.sees == "left eye") return left_eye;
      if (c.sees == "right eye") return right_eye;
      return middle;  // both eyes, the face, a scene
    };
    // The screen straight ahead, at its distance, as big as Calibrate's Targets are shown on says.
    const TargetScreen scr = target_screen();
    const double sd = scr.distance_mm;
    const double sw = scr.width_mm > 0 ? scr.width_mm : 520.0;
    const double sh = scr.size.x > 0 ? sw * scr.size.y / scr.size.x : sw * 0.5625;
    const P3 screen[4] = {{sd, -sw / 2, -sh / 2}, {sd, sw / 2, -sh / 2}, {sd, sw / 2, sh / 2}, {sd, -sw / 2, sh / 2}};  // from the top left
    const P3 screen_center{sd, 0, 0};
    // Fit everything drawn; then the zoom and the pan.
    std::vector<P3> pts = {left_eye, right_eye, {-160, 0, 0}, {0, 0, 85}, {0, 0, -85}};
    for (const auto& q : screen) pts.push_back(q);
    for (const auto& c : cams) pts.push_back(P3{c.rig.x, c.rig.y, c.rig.z});
    for (const auto& l : shared.lights) {
      const oi::Vec3 a = oi::light_axis(l);
      pts.push_back({l.x, l.y, l.z});
      pts.push_back({l.x + 25 * a.x, l.y + 25 * a.y, l.z + 25 * a.z});
    }
    // The fit doesn't depend on how it is turned (a turn changes neither the scale nor the middle): the middle of the box around everything, and the
    // radius that holds it.
    P3 lo{1e9, 1e9, 1e9}, hi{-1e9, -1e9, -1e9};
    for (const auto& q : pts) {
      lo = {std::min(lo.x, q.x), std::min(lo.y, q.y), std::min(lo.z, q.z)};
      hi = {std::max(hi.x, q.x), std::max(hi.y, q.y), std::max(hi.z, q.z)};
    }
    const P3 mid{(lo.x + hi.x) / 2, (lo.y + hi.y) / 2, (lo.z + hi.z) / 2};
    double radius = 1;
    for (const auto& q : pts) radius = std::max(radius, std::hypot(q.x - mid.x, std::hypot(q.y - mid.y, q.z - mid.z)));
    const float margin = 40;
    const float fit = static_cast<float>(std::max(1.0f, std::min(size.x, size.y) - 2 * margin) / (2 * radius));
    if (reset || !rig_target_set_) {
      rig_target_[0] = mid.x, rig_target_[1] = mid.y, rig_target_[2] = mid.z;
      rig_target_set_ = true;
      if (reset) rig_zoom_ = 1;
    }
    // The screen's right and down as world directions (what `view` gives them): the pan and the pointer's place move the target along them.
    const double rx = std::sin(yaw), ry = -std::cos(yaw), rz = 0;
    const double ux = std::cos(yaw) * std::sin(pitch), uy = std::sin(yaw) * std::sin(pitch), uz = std::cos(pitch);
    const ImVec2 middle_px(p0.x + size.x * 0.5f, p0.y + size.y * 0.5f);
    float scale = fit * rig_zoom_;
    if (panning) {
      const double sx = io.MouseDelta.x / scale, sy = io.MouseDelta.y / scale;
      rig_target_[0] -= sx * rx + sy * ux, rig_target_[1] -= sx * ry + sy * uy, rig_target_[2] -= sx * rz + sy * uz;
    }
    if (zooming) {  // the point under the pointer stays under it
      const double sx = (io.MousePos.x - middle_px.x) / scale, sy = (io.MousePos.y - middle_px.y) / scale;
      const double qx = rig_target_[0] + sx * rx + sy * ux, qy = rig_target_[1] + sx * ry + sy * uy, qz = rig_target_[2] + sx * rz + sy * uz;
      rig_zoom_ = std::clamp(rig_zoom_ * std::pow(1.15f, io.MouseWheel), 0.2f, 40.0f);
      scale = fit * rig_zoom_;
      const double nx = (io.MousePos.x - middle_px.x) / scale, ny = (io.MousePos.y - middle_px.y) / scale;
      rig_target_[0] = qx - nx * rx - ny * ux, rig_target_[1] = qy - nx * ry - ny * uy, rig_target_[2] = qz - nx * rz - ny * uz;
    }
    const ImVec2 tv = view({rig_target_[0], rig_target_[1], rig_target_[2]});
    const ImVec2 center(middle_px.x - scale * tv.x, middle_px.y - scale * tv.y);
    auto to_screen = [&](P3 q) {
      const ImVec2 v = view(q);
      return ImVec2(center.x + v.x * scale, center.y + v.y * scale);
    };
    dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
    ImFont* small = ui::fonts().small;
    const float small_px = small->FontSize * ImGui::GetIO().FontGlobalScale;
    auto label = [&](ImVec2 at, ImU32 color, const char* text) {
      const float tw = small->CalcTextSizeA(small_px, FLT_MAX, 0, text).x;
      const float tx = at.x + 10 + tw > p0.x + size.x - 4 ? at.x - 10 - tw : at.x + 10;  // on the side with room
      dl->AddText(small, small_px, ImVec2(tx, at.y - small_px * 0.5f), color, text);
    };
    // The screen, world-fixed, and each eye's line of sight to its center.
    for (int k = 0; k < 4; ++k) dl->AddLine(to_screen(screen[k]), to_screen(screen[(k + 1) % 4]), col::kWarn, 1.5f);
    char screen_label[64];
    std::snprintf(screen_label, sizeof screen_label, "screen %.0f mm", sd - oi::typical_cornea_tip_mm());  // from the cornea's tip, as the setting shows it
    label(to_screen(screen[0]), col::kWarn, screen_label);
    for (const P3 e : {left_eye, right_eye}) {
      dl->AddLine(to_screen(e), to_screen(screen_center), e.y < 0 ? col::kLeft : col::kRight, 1.5f);
    }
    dl->AddCircleFilled(to_screen(screen_center), 4.0f, col::kWarn);
    // The head and the eyes.
    dl->AddCircle(to_screen({-75, 0, 0}), 85.0f * scale, col::kBorder, 48, 1.5f);
    // The rig's frame (SPEC 9.2, PLUGINS-SPEC 8.14), its axes drawn from the point between the tips of the typical eyes' corneas (the PI, 2026-11-28: the
    // distances shown are from there, as they are measured), the head at rest, each axis toward its positive side. The cameras' and the lights' x, y and z are
    // shown from it too (D527); what is kept is from the point between the eyes' centers, 13.5 mm behind it.
    {
      const ImVec2 o = to_screen({oi::typical_cornea_tip_mm(), 0, 0});
      auto axis = [&](P3 tip, ImU32 color, const char* text) {
        const ImVec2 b = to_screen(tip);
        dl->AddLine(o, b, color, 2.0f);
        const float dx = b.x - o.x, dy = b.y - o.y, n = std::sqrt(dx * dx + dy * dy);
        if (n > 1.0f) {  // its arrowhead, unless it points at the viewer
          const float ux = dx / n, uy = dy / n, h = 7.0f;
          dl->AddTriangleFilled(b, ImVec2(b.x - h * ux - 0.5f * h * uy, b.y - h * uy + 0.5f * h * ux),
                                ImVec2(b.x - h * ux + 0.5f * h * uy, b.y - h * uy - 0.5f * h * ux), color);
        }
        label(b, color, text);
      };
      constexpr double kLen = 30.0;  // mm
      const double x0 = oi::typical_cornea_tip_mm();
      axis({x0 + kLen, 0, 0}, IM_COL32(229, 83, 75, 255), "x");
      axis({x0, kLen, 0}, IM_COL32(76, 175, 80, 255), "y");
      axis({x0, 0, kLen}, IM_COL32(66, 133, 244, 255), "z");
      dl->AddCircleFilled(o, 3.0f, col::kText);
    }
    // Each eye's globe as large as the default eye model makes it (the typical iris).
    const float globe_r = static_cast<float>(oi::eye_outline(oi::EyeShape{}, oi::kTypicalIrisMm).globe_radius_mm) * scale;
    // The eyes where they usually are, dashed: no subject's sit exactly there (PLUGINS-SPEC 8.12).
    for (int eye = 0; eye < oi::kEyeCount; ++eye) {
      const P3 e = eye == 0 ? left_eye : right_eye;
      std::vector<ImVec2> outline;
      const ImVec2 c = to_screen(e);
      const float r = globe_r;
      for (int k = 0; k <= 32; ++k) {
        const float a = 6.2831853f * static_cast<float>(k) / 32.0f;
        outline.emplace_back(c.x + r * std::cos(a), c.y + r * std::sin(a));
      }
      if (r > 0) dashed_polyline(dl, outline, eye == 0 ? col::kLeft : col::kRight, 1.5f);
    }
    dl->AddText(small, small_px, to_screen({left_eye.x, left_eye.y, left_eye.z + 16}), col::kLeftLight, "L");
    dl->AddText(small, small_px, to_screen({right_eye.x, right_eye.y, right_eye.z + 16}), col::kRightLight, "R");
    // This subject's eyes, solid, where the 3D eye model found them, moved with the head as the
    // sample shown says (PLUGINS-SPEC 8.12 part 4).
    {
      std::array<bool, oi::kEyeCount> found{};
      const oi::EyePlaces subject = eyes_now(calibration_list(), &found);
      for (int e = 0; e < oi::kEyeCount; ++e) {
        if (!found[static_cast<std::size_t>(e)]) continue;
        const oi::Vec3& q = subject[static_cast<std::size_t>(e)];
        if (const float r = globe_r; r > 0) dl->AddCircle(to_screen({q.x, q.y, q.z}), r, e == 0 ? col::kLeft : col::kRight, 32, 2.0f);
      }
    }
    // The cameras, each a small body with a frustum for what it sees and a tab on its top, in its pose (PLUGINS-SPEC 8.14): the camera's frame has x across,
    // y down and z forward; a camera seen through a mirror (its image in it) has dashed edges.
    for (const auto& c : cams) {
      const ImU32 color = col::kGood;  // cameras green, lights yellow: the same whether fixed to the head or the world
      const P3 from = origin_of(c);
      const ImVec2 a = to_screen(from), b = to_screen(P3{c.rig.x, c.rig.y, c.rig.z});
      if (c.rig.mirror) {
        dashed_line(dl, a, b, col::alpha(color, 150), 1.2f);
      } else {
        dl->AddLine(a, b, col::alpha(color, 150), 1.2f);
      }
      const oi::Pose pose = oi::rig_from_camera(c.rig);
      auto at = [&](double x, double y, double z) {
        const oi::Vec3 q = pose({.x = x, .y = y, .z = z});
        return to_screen({q.x, q.y, q.z});
      };
      auto edge = [&](ImVec2 p, ImVec2 q, float thickness) {
        if (c.rig.mirror) {
          dashed_line(dl, p, q, color, thickness);
        } else {
          dl->AddLine(p, q, color, thickness);
        }
      };
      // What it sees: a pyramid from the lens to a rectangle 40 mm ahead, as wide as its sensor and focal length make it (no wider than 1.5 times its depth).
      {
        const double sw = c.rig.sensor_width > 0 ? c.rig.sensor_width : 640.0, sh = c.rig.sensor_height > 0 ? c.rig.sensor_height : 480.0;
        const double depth = 40.0, tx = std::min(1.5, 0.5 * sw / std::max(1.0, c.rig.focal_px)), ty = std::min(1.5, 0.5 * sh / std::max(1.0, c.rig.focal_px));
        const ImVec2 far[4] = {at(-depth * tx, -depth * ty, depth), at(depth * tx, -depth * ty, depth), at(depth * tx, depth * ty, depth),
                               at(-depth * tx, depth * ty, depth)};
        const ImVec2 lens = at(0, 0, 0);
        dl->AddConvexPolyFilled(const_cast<ImVec2*>(far), 4, col::alpha(color, 28));
        for (int k = 0; k < 4; ++k) {
          edge(lens, far[k], 1.0f);
          edge(far[k], far[(k + 1) % 4], 1.0f);
        }
      }
      // The body: a box 12 wide, 9 tall and 14 deep behind the lens, and on its top (the image's up) a tab.
      {
        const double hw = 6.0, hh = 4.5, back = -14.0;
        ImVec2 front[4], rear[4];
        const double xs[4] = {-hw, hw, hw, -hw}, ys[4] = {-hh, -hh, hh, hh};
        for (int k = 0; k < 4; ++k) {
          front[k] = at(xs[k], ys[k], 0);
          rear[k] = at(xs[k], ys[k], back);
        }
        dl->AddConvexPolyFilled(front, 4, col::alpha(color, 90));
        for (int k = 0; k < 4; ++k) {
          edge(front[k], front[(k + 1) % 4], 1.5f);
          edge(rear[k], rear[(k + 1) % 4], 1.0f);
          edge(front[k], rear[k], 1.0f);
        }
        const ImVec2 tab[3] = {at(-3, -hh, back / 2), at(3, -hh, back / 2), at(0, -hh - 4.5, back / 2)};
        dl->AddTriangleFilled(tab[0], tab[1], tab[2], color);
      }
      // Its number beside it; the key says what the rest means.
      char text[16];
      std::snprintf(text, sizeof text, "%d", c.n);
      label(b, color, text);
    }
    // The lights, head-fixed or world-fixed as the rig says: each a cone along its axis, its sides at the beam (the angle where its intensity is half), 25 mm long.
    for (const auto& l : shared.lights) {
      const ImVec2 q = to_screen({l.x, l.y, l.z});
      const oi::Vec3 a = oi::light_axis(l);
      const double ax_h = std::sqrt(a.x * a.x + a.y * a.y);
      const oi::Vec3 u = ax_h > 1e-9 ? oi::Vec3{-a.y / ax_h, a.x / ax_h, 0.0} : oi::Vec3{0.0, 1.0, 0.0};  // across the axis, level
      const oi::Vec3 v = {a.y * u.z - a.z * u.y, a.z * u.x - a.x * u.z, a.x * u.y - a.y * u.x};           // across it, in its vertical plane
      const double len = 25.0, cb = std::cos(l.beam * oi::kRadPerDeg) * len, r = std::sin(l.beam * oi::kRadPerDeg) * len;
      std::vector<ImVec2> rim;
      for (int k = 0; k < 24; ++k) {
        const double t = 6.283185307 * k / 24.0, cu = std::cos(t) * r, cv = std::sin(t) * r;
        rim.push_back(to_screen({l.x + cb * a.x + cu * u.x + cv * v.x, l.y + cb * a.y + cu * u.y + cv * v.y, l.z + cb * a.z + cu * u.z + cv * v.z}));
      }
      dl->AddConvexPolyFilled(rim.data(), static_cast<int>(rim.size()), col::alpha(col::kLight, 26));
      dl->AddPolyline(rim.data(), static_cast<int>(rim.size()), col::alpha(col::kLight, 120), ImDrawFlags_Closed, 1.0f);
      for (int k = 0; k < 24; k += 6) dl->AddLine(q, rim[static_cast<std::size_t>(k)], col::alpha(col::kLight, 120), 1.0f);
      const ImVec2 tip = to_screen({l.x + len * a.x, l.y + len * a.y, l.z + len * a.z});
      dl->AddLine(q, tip, col::kLight, 2.0f);
      const float dx = tip.x - q.x, dy = tip.y - q.y, n = std::sqrt(dx * dx + dy * dy);
      if (n > 1.0f) {  // its arrowhead, unless it points at the viewer
        const float ux = dx / n, uy = dy / n, h = 6.0f;
        dl->AddTriangleFilled(tip, ImVec2(tip.x - h * ux - 0.5f * h * uy, tip.y - h * uy + 0.5f * h * ux), ImVec2(tip.x - h * ux + 0.5f * h * uy, tip.y - h * uy - 0.5f * h * ux),
                              col::kLight);
      }
      dl->AddCircleFilled(q, 3.5f, col::kLight);
    }
    dl->PopClipRect();
    const float ly = p0.y + size.y - small_px - 8;
    float x = p0.x + 8;
    auto key = [&](ImU32 color, bool dot, const char* text) {
      if (dot) {
        dl->AddCircleFilled(ImVec2(x + 4, ly + 6), 3.0f, color);
      } else {
        dl->AddRectFilled(ImVec2(x, ly + 2), ImVec2(x + 8, ly + 10), color, 2);
      }
      dl->AddText(small, small_px, ImVec2(x + 12, ly), col::kTextDim, text);
      x += 12 + small->CalcTextSizeA(small_px, FLT_MAX, 0, text).x + 16;
    };
    key(col::kGood, false, "cameras");
    key(col::kLight, true, "lights");
    key(col::kLeft, false, "lines of sight");
  }

  /// A preview of what a camera would see, drawn by a source that simulates eyes (rig.preview),
  /// fetched again in the background whenever its rig changes, one at a time.
  struct RigPreview {
    std::string wanted;   // the rig it should show (its settings, as text)
    std::string fetched;  // the rig the image or the error is for
    Texture texture;
    std::vector<std::uint8_t> gray;
    int width = 0, height = 0;
    bool fresh = false;   // gray changed: upload it
    std::uint64_t asked = 0;  // when it was last asked for (a count), so the one waiting longest goes next
    std::string by, error;
  };

  void request_rig_previews(const std::vector<RigCamera>& cams, const oi::RigShared& shared) {
    double display = 600;
    std::string eye;  // the subject's kind of eye and its edits: the preview draws them
    {
      const auto snap = client_->settings()->snapshot();
      if (const int i = snap->index_of(oi::kRigScreenDistance); i >= 0) {
        if (const auto* d = std::get_if<double>(&snap->value(i))) display = *d;
      }
      for (const char* path : {oi::kSubjectPopulation, oi::kSubjectPopulationEdited}) {
        if (const int i = snap->index_of(path); i >= 0) {
          if (const auto* t = std::get_if<std::string>(&snap->value(i))) eye += *t + '|';
        }
      }
    }
    int next = -1;
    {
      std::lock_guard lock(rig_preview_mutex_);
      for (const auto& c : cams) {
        RigPreview& pv = rig_previews_[c.n];
        pv.wanted = oi::to_json(c.rig).dump() + oi::to_json(shared).dump() + c.sees + std::to_string(display) + eye;
        if (pv.wanted != pv.fetched && (next < 0 || pv.asked < rig_previews_[next].asked)) next = c.n;
      }
      for (auto& [n, pv] : rig_previews_) {
        if (pv.fresh) {
          pv.texture.rgba.resize(static_cast<std::size_t>(pv.width) * static_cast<std::size_t>(pv.height) * 4);
          for (std::size_t i = 0; i < pv.gray.size(); ++i) {
            const std::uint8_t g = pv.gray[i];
            pv.texture.rgba[4 * i] = pv.texture.rgba[4 * i + 1] = pv.texture.rgba[4 * i + 2] = g;
            pv.texture.rgba[4 * i + 3] = 255;
          }
          pv.texture.upload(pv.width, pv.height);
          pv.fresh = false;
        }
      }
    }
    if (next < 0 || rig_preview_busy_) return;
    if (rig_preview_thread_.joinable()) rig_preview_thread_.join();
    rig_preview_busy_ = true;
    std::string wanted;
    {
      std::lock_guard lock(rig_preview_mutex_);
      wanted = rig_previews_[next].wanted;
      rig_previews_[next].asked = ++rig_preview_asks_;
    }
    rig_preview_thread_ = std::thread([this, next, wanted] {
      std::vector<std::uint8_t> gray;
      int w = 0, h = 0;
      std::string by, error;
      try {
        const oi::Json r = client_->call("rig.preview", {{"camera", next}, {"width", 320}});
        gray = oi::base64_decode(r.value("pixels", ""));
        w = r.value("width", 0);
        h = r.value("height", 0);
        by = r.value("by", "");
        if (gray.size() != static_cast<std::size_t>(w) * static_cast<std::size_t>(h)) error = "the preview came back damaged";
      } catch (const std::exception& e) {
        error = e.what();
      }
      std::lock_guard lock(rig_preview_mutex_);
      RigPreview& pv = rig_previews_[next];
      pv.fetched = wanted;
      pv.error = error;
      pv.by = by;
      if (error.empty()) {
        pv.gray = std::move(gray);
        pv.width = w;
        pv.height = h;
        pv.fresh = true;
      }
      rig_preview_busy_ = false;
    });
  }

  /// What the calibrations start from at each eye a camera sees: "left eye: 105 mm away, a pixel is
  /// 0.0768 mm".
  static std::string rig_at_eyes(const RigCamera& c, const oi::RigShared& shared) {
    std::string out;
    for (int e = 0; e < oi::kEyeCount; ++e) {
      const bool both = c.sees == "both eyes";
      if (!both && c.sees != (e == 0 ? "left eye" : "right eye")) continue;
      const oi::EyeView v = oi::eye_view(c.rig, e);
      char buf[160];
      std::snprintf(buf, sizeof buf, "%s%s eye: %.0f mm from the cornea, a pixel is %.4f mm", out.empty() ? "" : "; ",
                    oi::eye_key(e), v.distance - oi::typical_cornea_tip_mm(), v.mm_per_px);
      out += buf;
    }
    return out;
  }

  /// The cameras' views, by what they see, in the order they're shown: as if facing the subject
  /// (the right eye's on the left, unless ui.eye_order says by name), then cameras of both eyes, then
  /// the others; each in camera order.
  std::vector<std::vector<const RigCamera*>> rig_view_groups(const std::vector<RigCamera>& cams) {
    const oi::Value order = value_of("ui.eye_order");
    const bool facing = !std::holds_alternative<std::string>(order) || std::get<std::string>(order) != "by name";
    const std::string first = facing ? "right eye" : "left eye", second = facing ? "left eye" : "right eye";
    std::vector<std::vector<const RigCamera*>> out;
    for (const std::string& sees : {first, second, std::string("both eyes")}) {
      std::vector<const RigCamera*> g;
      for (const auto& c : cams) {
        if (c.sees == sees) g.push_back(&c);
      }
      if (!g.empty()) out.push_back(std::move(g));
    }
    std::vector<const RigCamera*> others;
    for (const auto& c : cams) {
      if (c.sees != first && c.sees != second && c.sees != "both eyes") others.push_back(&c);
    }
    if (!others.empty()) out.push_back(std::move(others));
    return out;
  }

  /// The views' tiles and rows: all in one row when they fit (150 points or more each, at most 300
  /// wide); otherwise each eye's cameras on rows of their own.
  struct RigViewsLayout {
    std::vector<std::vector<const RigCamera*>> rows;
    float tile_w = 0, tile_h = 0;
  };
  RigViewsLayout rig_views_layout(const std::vector<RigCamera>& cams, float width, float live_aspect = 0) {
    RigViewsLayout l;
    const int n = static_cast<int>(cams.size());
    if (n == 0) return l;
    const float gap = 10;
    const auto groups = rig_view_groups(cams);
    const int fit = std::max(1, static_cast<int>((width + gap) / (150 + gap)));
    int per_row = std::min(n, fit);
    if (n > fit) {
      // Each eye on its own rows: as wide as its largest group allows.
      std::size_t widest = 1;
      for (const auto& g : groups) widest = std::max(widest, g.size());
      per_row = std::min(fit, static_cast<int>(widest));
      for (const auto& g : groups) {
        for (std::size_t k = 0; k < g.size(); k += static_cast<std::size_t>(per_row)) {
          l.rows.emplace_back(g.begin() + static_cast<std::ptrdiff_t>(k),
                              g.begin() + static_cast<std::ptrdiff_t>(std::min(g.size(), k + static_cast<std::size_t>(per_row))));
        }
      }
    } else {
      l.rows.emplace_back();
      for (const auto& g : groups) l.rows.back().insert(l.rows.back().end(), g.begin(), g.end());
    }
    l.tile_w = std::min(300.0f, (width - gap * static_cast<float>(per_row - 1)) / static_cast<float>(per_row));
    float aspect = live_aspect > 0 ? live_aspect : 0.75f;  // until a view is drawn
    if (live_aspect <= 0) {
      std::lock_guard lock(rig_preview_mutex_);
      for (const auto& c : cams) {
        const auto it = rig_previews_.find(c.n);
        if (it != rig_previews_.end() && it->second.width > 0) {
          aspect = static_cast<float>(it->second.height) / static_cast<float>(it->second.width);
          break;
        }
      }
    }
    l.tile_h = l.tile_w * aspect;
    return l;
  }

  /// Settings, Rig: what every camera would see of a typical subject looking at the screen's
  /// center, together, under the drawing (the PI, 2026-11-14), in the eyes' order as if facing the
  /// subject. Clicking one shows its camera's card.
  void draw_rig_views(const std::vector<RigCamera>& cams, const oi::RigShared& shared, float width,
                      const std::vector<oi::FrameRef>& live) {
    // What the previews are (D585): the renders of the rig, or the cameras' own images while tracking. Only the renders are asked for.
    float live_aspect = 0;
    if (rig_real_previews_) {
      for (const auto& c : cams) {
        if (c.n < static_cast<int>(live.size()) && live[static_cast<std::size_t>(c.n)] && live[static_cast<std::size_t>(c.n)]->width() > 0) {
          live_aspect = static_cast<float>(live[static_cast<std::size_t>(c.n)]->height()) / static_cast<float>(live[static_cast<std::size_t>(c.n)]->width());
          break;
        }
      }
    }
    const RigViewsLayout l = rig_views_layout(cams, width, live_aspect);
    if (l.rows.empty()) return;
    ImGui::Dummy(ImVec2(0, 4));
    for (const bool real : {false, true}) {
      ImGui::PushID(real ? "real" : "render");
      if (ui::icon_button("previews", Icon::None, real ? "Cameras" : "Renders", rig_real_previews_ == real ? Tone::Primary : Tone::Neutral)) {
        rig_real_previews_ = real;
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip("%s", real ? "Show what the cameras see now (while tracking)."
                               : "Show what the rig would see: a typical subject looking at the screen's center, drawn from the rig as it is.");
      }
      ImGui::PopID();
      ImGui::SameLine(0, 4);
    }
    ui::caption("%s", rig_real_previews_ ? "What each camera sees now." : "What each camera would see: a typical subject looking at the screen's center, with the rig as it is.");
    const float gap = 10;
    std::vector<std::pair<const RigCamera*, bool>> order;  // each camera, and whether it starts a row
    for (const auto& row : l.rows) {
      for (std::size_t k = 0; k < row.size(); ++k) order.emplace_back(row[k], k == 0);
    }
    for (std::size_t k = 0; k < order.size(); ++k) {
      const RigCamera& c = *order[k].first;
      if (!order[k].second) ImGui::SameLine(0, gap);
      ImGui::BeginGroup();
      ImGui::PushID(c.n);
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      const ImVec2 size(l.tile_w, l.tile_h);
      const bool clicked = ImGui::InvisibleButton("##view", size);
      const bool hovered = ImGui::IsItemHovered();
      ImDrawList* dl = ImGui::GetWindowDrawList();
      std::string tip;
      // An image is drawn at its own proportions, centered in the tile (a camera whose frames are turned a quarter, or of another size, is not
      // the first one's shape).
      auto draw_fitted = [&](ImTextureID texture, int w, int h) {
        dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), col::kField, 4.0f);
        const float scale = std::min(size.x / static_cast<float>(w), size.y / static_cast<float>(h));
        const ImVec2 shown(static_cast<float>(w) * scale, static_cast<float>(h) * scale);
        const ImVec2 a(p0.x + (size.x - shown.x) * 0.5f, p0.y + (size.y - shown.y) * 0.5f);
        dl->AddImage(texture, a, ImVec2(a.x + shown.x, a.y + shown.y));
      };
      if (rig_real_previews_) {
        const bool has = c.n < static_cast<int>(live.size()) && live[static_cast<std::size_t>(c.n)];
        if (has) {
          if (rig_camera_textures_.size() <= static_cast<std::size_t>(c.n)) rig_camera_textures_.resize(static_cast<std::size_t>(c.n) + 1);
          rig_camera_textures_[static_cast<std::size_t>(c.n)].update(*live[static_cast<std::size_t>(c.n)]);
          draw_fitted(rig_camera_textures_[static_cast<std::size_t>(c.n)].im(), live[static_cast<std::size_t>(c.n)]->width(), live[static_cast<std::size_t>(c.n)]->height());
          tip = "The camera's image now. ";
        } else {
          dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), col::kField, 4.0f);
          const std::string t = "No image: tracking is not running.";
          const ImVec2 ts = ImGui::CalcTextSize(t.c_str(), nullptr, false, size.x - 12);
          dl->AddText(nullptr, 0, ImVec2(p0.x + 6, p0.y + (size.y - ts.y) * 0.5f), col::kTextDim, t.c_str(), nullptr, size.x - 12);
        }
      } else {
        std::lock_guard lock(rig_preview_mutex_);
        const RigPreview& pv = rig_previews_[c.n];
        if (pv.texture.id != 0 && pv.width > 0) {
          draw_fitted(pv.texture.im(), pv.width, pv.height);
          tip = pv.by.empty() ? std::string() : "Drawn by " + pv.by + ". ";
          if (pv.wanted != pv.fetched) tip += "Drawing again\xE2\x80\xA6 ";
        } else {
          dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), col::kField, 4.0f);
          const std::string t = pv.error.empty() ? std::string("Drawing\xE2\x80\xA6") : "No view: " + pv.error;
          const ImVec2 ts = ImGui::CalcTextSize(t.c_str(), nullptr, false, size.x - 12);
          dl->AddText(nullptr, 0, ImVec2(p0.x + 6, p0.y + (size.y - ts.y) * 0.5f), col::kTextDim, t.c_str(), nullptr, size.x - 12);
        }
      }
      // Its eye's color around it; the camera whose card is chosen, in the accent color.
      const ImU32 edge = c.sees == "left eye" ? col::kLeft : c.sees == "right eye" ? col::kRight : col::kBorder;
      dl->AddRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), rig_selected_ == c.n || hovered ? col::kAccent : edge, 4.0f, 0,
                  rig_selected_ == c.n ? 2.5f : 1.5f);
      if (hovered) {
        const std::string at_eye = rig_at_eyes(c, shared);
        ui::tooltip("Camera %d%s. %s%s\nClick for its card.", c.n, c.sees.empty() ? "" : (", sees " + c.sees).c_str(), tip.c_str(),
                    at_eye.c_str());
      }
      if (clicked) {
        rig_selected_ = c.n;
        rig_scroll_to_ = c.n;
      }
      ImGui::PushFont(ui::fonts().small);
      const std::string label = "Camera " + std::to_string(c.n) + (c.sees.empty() ? "" : " \xC2\xB7 " + c.sees);
      ImGui::TextColored(col::vec(rig_selected_ == c.n ? col::kText : col::kTextDim), "%s",
                         fit_text(label, l.tile_w).c_str());
      ImGui::PopFont();
      ImGui::PopID();
      ImGui::EndGroup();
    }
  }

  /// The rig's cameras calibrated, all of them at once (the PI, 2026-11-23: "add the camera calibration
  /// options for using iris, or dot pattern to the rig window ... it should be the entire rig"): how
  /// they're known, the two ways to measure them (each opens its tool in place of the 3D view; typed in is
  /// the numbers below), and forgetting it (D573).
  void draw_rig_calibration(const std::vector<RigCamera>& cams) {
    if (cams.empty()) return;
    std::vector<std::string> known;
    for (const auto& c : cams) {
      const oi::Value v = value_of(oi::camera_rig_prefix(c.n) + "calibration");
      known.push_back(std::holds_alternative<std::string>(v) ? std::get<std::string>(v) : "none");
    }
    const bool same = std::all_of(known.begin(), known.end(), [&](const std::string& k) { return k == known.front(); });
    const bool any = std::any_of(known.begin(), known.end(), [](const std::string& k) { return k != "none"; });
    ui::begin_card("rigcalibration", 0, col::kGood);
    ui::card_title("Camera calibration");
    ImGui::PushTextWrapPos(0);
    std::string how;
    if (same) {
      how = camera_known_text(known.front());
    } else {  // each camera's, until they're calibrated together
      for (std::size_t k = 0; k < cams.size(); ++k) {
        how += (how.empty() ? "" : "; ") + ("camera " + std::to_string(cams[k].n)) + ": " + camera_known_text(known[k]);
      }
    }
    how[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(how[0])));
    if (same && !any) {
      ImGui::TextColored(col::vec(col::kWarn), "%s: nothing that needs the cameras can run.", how.c_str());
    } else {
      ui::caption("%s.", how.c_str());
    }
    ImGui::PopTextWrapPos();
    const bool active = calibration_status().value("active", false);
    const bool open = cams_.open || grid_cal_.open;
    // Not tracking: it starts tracking and then opens (the PI, 2026-11-24).
    const bool can_run = (running() || can_start()) && !active && !open && camera_way_pending_.empty();
    for (const CameraWay& w : kCameraWays) {
      ImGui::PushID(w.id);
      if (ui::icon_button("run", Icon::Play, w.name, can_run ? Tone::Primary : Tone::Neutral, can_run)) {
        if (running()) {
          calibrate_cameras(w.id);
        } else {
          camera_way_pending_ = w.id;  // opens once tracking, started for it, has a frame
          start_tracking();
        }
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("%s\n\n%s",
                    !running() && !start_refused_text().empty() ? start_refused_text().c_str()
                    : !running() ? "Starts tracking, then opens here: it needs the cameras live."
                    : active   ? "A calibration is running."
                    : open     ? "Already open, in place of the rig's view."
                               : "Every camera at once; its tool takes the place of the rig's view.",
                    w.what);
      }
      ImGui::PopID();
      ImGui::SameLine(0, 10);
    }
    if (active) {  // never a dead end: what keeps the ways off can be stopped from here
      if (ui::icon_button("stopcal", Icon::Stop, "Stop calibrating", Tone::Neutral)) run("calibration.stop");
      if (ImGui::IsItemHovered()) ui::tooltip("An eye calibration is running: stop it to calibrate the cameras.");
      ImGui::SameLine(0, 10);
    }
    if (ui::icon_button("forget", Icon::None, "Forget", Tone::Ghost, any && can("settings.set"))) {
      for (const auto& c : cams) set_setting(oi::camera_rig_prefix(c.n) + "calibration", std::string("none"));
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Every camera not calibrated, then: calibrate them again. Their numbers stay; typing one makes it "
                  "typed in.");
    }
    ui::end_card();
    ImGui::Spacing();
  }

  /// What a row of the Eye model tab is a number of: the part of the drawing to light while the row is hovered or dragged (the PI,
  /// 2026-11-24: "I can't totally follow what things depend on each other"), with its size drawn as a dimension line.
  enum class EyePart {
    None,
    Radius, CorneaCenter, CorneaRadius, Iris, PupilOffset, PupilSize, Kappa, Reach,
    LensDepth, LensThickness, LensFront, LensBack,
    LimbusPlane, PupilDistance, Apex, C1toC4  // the last four follow from the numbers above
  };

  /// The eye model drawn to scale in a section through its axis (the PI, 2026-11-24: "on the left a visual graphic of the eye model"), front to
  /// the right, everything from the population as a person has it: the globe, the sclera's sphere about the eye's rest center `B`, of radius
  /// `R` (the cornea's and the iris's make it: the sphere through the limbus's ring), the cornea's sphere (its center `C1`, its cap solid), the limbus, the pupil between its smallest and largest, the lens (its two
  /// surfaces, and `C4`, the center of the back one, which is P4's mirror), the two rotation axes (`A` aside, `B` up and down), the pupil's axis
  /// and the visual axis kappa from it, back to the globe's far side, the fovea. `R` is the globe's radius, the sclera's, without the cornea (the PI,
  /// 2026-11-24: "R should be the radius of the globe, the sclera. Without cornea"); the cornea's center and radius, the iris and the pupil's offset
  /// behind the limbus's plane are the numbers, the limbus's plane (which holds the iris), the pupil's distance and R follow, and R edited scales
  /// them all. The scale holds while a number is dragged (it follows the radius of the kind
  /// the numbers started from), so only the part that changes moves; the part whose row is hovered is lit with its size.
  void draw_eye_diagram(const oi::EyePopulation& pop, ImVec2 size) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##eyediagram", size);
    dl->AddRectFilled(origin, ImVec2(origin.x + size.x, origin.y + size.y), col::kField, 6.0f);
    dl->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
    const oi::EyeShape shape = pop.shape();
    const double R = pop.globe_radius_mm();
    const double limbus_x = pop.limbus_depth_mm(), limbus_r = 0.5 * pop.iris_mm();
    const double d = shape.pupil_distance_mm * (1.0 / std::clamp(pop.reach_ratio.mean, 0.5, 1.5) - 1.0);  // axis A behind B
    const double rc = shape.cornea_radius_mm, c1 = shape.cornea_offset_mm, apex = shape.apex_mm(), px = shape.pupil_distance_mm;
    const double globe = R;
    const auto& optics = pop.optics;
    const double lens_front = apex - pop.mm(optics.lens_depth), lens_back = lens_front - pop.mm(optics.lens_thickness);
    const double rf = pop.mm(optics.lens_front_radius), rb = pop.mm(optics.lens_back_radius);
    const double c4 = lens_back + rb;
    // The scale: from the radius of the kind the numbers started from, so dragging one number doesn't zoom the rest (a bigger radius
    // than that zooms out to keep the eye in view).
    const oi::EyePopulation* base = pop.based_on.empty() ? nullptr : oi::EyePopulations::instance().find(pop.based_on);
    const double rs = std::max(R, base ? base->globe_radius_mm() : R);
    const double back = 1.1 * rs, front = 1.9 * rs, half_height = 1.12 * rs;
    const float scale = static_cast<float>(std::min((size.x - 28.0f) / (back + front), (size.y - 64.0f) / (2.0 * half_height)));
    const float cx = origin.x + 14.0f + static_cast<float>(back) * scale, cy = origin.y + 0.5f * (size.y - 20.0f);
    auto at = [&](double x, double y) { return ImVec2(cx + static_cast<float>(x) * scale, cy - static_cast<float>(y) * scale); };
    const EyePart hot = eye_hot_;
    const ImU32 lens_color = IM_COL32(120, 175, 235, 255), hot_color = col::kAccent;
    auto arc = [&](double ox, double oy, double r, double a0, double a1, int n) {
      std::vector<ImVec2> pts;
      for (int i = 0; i <= n; ++i) {
        const double a = a0 + (a1 - a0) * i / n;
        pts.push_back(at(ox + r * std::cos(a), oy + r * std::sin(a)));
      }
      return pts;
    };
    auto line = [&](const std::vector<ImVec2>& pts, ImU32 color, float width) { dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), color, 0, width); };
    auto dotted = [&](const std::vector<ImVec2>& pts, ImU32 color, float width) {
      for (std::size_t i = 0; i + 1 < pts.size(); i += 2) dl->AddLine(pts[i], pts[i + 1], color, width);
    };
    // A label at (x, y) mm: anchored left (0), right (1) or centered (2), `dy` px down.
    auto label = [&](double x, double y, const char* text, ImU32 color, int anchor, float dy) {
      const ImVec2 p = at(x, y), w = ImGui::CalcTextSize(text);
      // Kept inside the drawing (a small eye's labels would run off its left edge).
      const float left = std::clamp(p.x - (anchor == 1 ? w.x : anchor == 2 ? 0.5f * w.x : 0.0f), origin.x + 6.0f, std::max(origin.x + 6.0f, origin.x + size.x - 6.0f - w.x));
      dl->AddText(ImVec2(left, p.y + dy), color, text);
    };
    auto dot = [&](double x, double y, ImU32 color, float radius, bool filled) {
      if (filled) dl->AddCircleFilled(at(x, y), radius, color);
      else dl->AddCircle(at(x, y), radius, color, 0, 1.6f);
    };
    // A size as a dimension line between (x0, y0) and (x1, y1), with its text.
    auto dimension = [&](double x0, double y0, double x1, double y1, const char* what, double mm_or_deg, const char* unit) {
      dl->AddLine(at(x0, y0), at(x1, y1), hot_color, 2.2f);
      dl->AddCircleFilled(at(x0, y0), 3.2f, hot_color);
      dl->AddCircleFilled(at(x1, y1), 3.2f, hot_color);
      char text[96];
      std::snprintf(text, sizeof text, "%s %.2f %s", what, mm_or_deg, unit);
      const ImVec2 m((at(x0, y0).x + at(x1, y1).x) * 0.5f, (at(x0, y0).y + at(x1, y1).y) * 0.5f);
      const ImVec2 w = ImGui::CalcTextSize(text);
      dl->AddRectFilled(ImVec2(m.x - 0.5f * w.x - 3.0f, m.y - 8.0f - w.y), ImVec2(m.x + 0.5f * w.x + 3.0f, m.y - 6.0f), col::kField, 3.0f);
      dl->AddText(ImVec2(m.x - 0.5f * w.x, m.y - 7.0f - w.y), hot_color, text);
    };

    // The sclera's sphere about B, from behind the limbus round the back; the cornea's sphere, its cap solid and the rest dotted.
    {
      const double edge = std::atan2(limbus_r, limbus_x);
      line(arc(0.0, 0.0, globe, edge, 2 * oi::kPi - edge, 120), hot == EyePart::Radius ? hot_color : col::kTextDim, 2.0f);
      const double span = std::asin(std::clamp(limbus_r / rc, -1.0, 1.0));
      const ImU32 cornea_color = hot == EyePart::CorneaRadius ? hot_color : col::kText;
      line(arc(c1, 0.0, rc, -span, span, 48), cornea_color, 2.4f);
      dotted(arc(c1, 0.0, rc, span, 2 * oi::kPi - span, 96), col::kTextFaint, 1.0f);
      label(1.03 * globe * std::cos(2.25), 1.03 * globe * std::sin(2.25), "sclera", col::kTextDim, 1, -8.0f);
    }
    // The limbus, the iris's edge; the pupil, between its smallest and largest.
    {
      const bool lit = hot == EyePart::Iris || hot == EyePart::LimbusPlane;
      dl->AddLine(at(limbus_x, -limbus_r), at(limbus_x, limbus_r),
                  lit ? hot_color : col::kTextDim, lit ? 2.6f : 1.4f);
      label(limbus_x, limbus_r, "limbus", col::kTextDim, 0, -16.0f);
      const double lo = 0.5 * pop.mm(pop.pupil_min), hi = 0.5 * pop.mm(pop.pupil_max);
      const ImU32 pupil_color = (hot == EyePart::PupilOffset || hot == EyePart::PupilDistance || hot == EyePart::PupilSize) ? hot_color : col::kAccent;
      dl->AddLine(at(px, -hi), at(px, hi), pupil_color, 1.2f);
      dl->AddLine(at(px, -lo), at(px, lo), pupil_color, 4.0f);
      label(px, -hi, "pupil", col::kAccent, 0, 3.0f);
    }
    // The lens: its two surfaces (they need not close), and the center of the back one, C4.
    {
      const double reach = 0.999 * std::min(rf, rb);
      auto gap = [&](double y) {  // front surface's x minus the back's at height y: positive while the lens has thickness there
        return (lens_front - rf + std::sqrt(rf * rf - y * y)) - (lens_back + rb - std::sqrt(rb * rb - y * y));
      };
      double top = std::min(reach, std::max(1.25 * 0.5 * pop.mm(pop.pupil_max), 0.4 * R));
      if (gap(reach) > 0.0) top = std::min(top, reach);
      else {  // they meet: at the equator
        double lo = 0.0, hi = reach;
        for (int i = 0; i < 50; ++i) (gap(0.5 * (lo + hi)) > 0.0 ? lo : hi) = 0.5 * (lo + hi);
        top = lo;
      }
      const ImU32 color = (hot == EyePart::LensDepth || hot == EyePart::LensThickness || hot == EyePart::LensFront || hot == EyePart::LensBack)
                              ? hot_color : lens_color;
      auto surface = [&](double ox, double r, double sign) {
        std::vector<ImVec2> pts;
        for (int i = -40; i <= 40; ++i) {
          const double y = top * i / 40.0;
          pts.push_back(at(ox + sign * std::sqrt(std::max(0.0, r * r - y * y)), y));
        }
        return pts;
      };
      line(surface(lens_front - rf, rf, 1.0), color, 2.0f);
      line(surface(lens_back + rb, rb, -1.0), color, 2.0f);
      label(lens_front, top, "lens", lens_color, 1, -17.0f);
      dot(c4, 0.0, lens_color, 3.5f, false);
      label(c4, 0.0, "C4", lens_color, 2, 7.0f);
    }
    // The pupil's axis from the back of the eyeball forward, and the line of sight kappa from it through the pupil, back to the fovea.
    {
      const double k = pop.kappa_h_deg * oi::kPi / 180.0;
      dl->AddLine(at(-globe, 0.0), at(front, 0.0), col::kTextFaint, 1.0f);
      // From the pupil back along the line of sight to the back of the globe, the sclera's sphere about B: |P - t u| = globe.
      const double along = std::cos(k) * px;
      const double t = along + std::sqrt(std::max(0.0, along * along - px * px + globe * globe));
      const double fx = px - t * std::cos(k), fy = -t * std::sin(k), len = (front - px) / std::cos(k);
      const ImU32 sight = hot == EyePart::Kappa ? hot_color : col::kGood;
      dl->AddLine(at(fx, fy), at(px + len * std::cos(k), len * std::sin(k)), sight, hot == EyePart::Kappa ? 2.6f : 1.6f);
      dot(fx, fy, sight, 4.0f, true);
      label(fx + 0.02 * R, fy, "fovea", sight, 0, 6.0f);
      label(px + len * std::cos(k), len * std::sin(k), "visual axis", sight, 1, -28.0f);
      label(front, 0.0, "optical axis", col::kTextDim, 1, 4.0f);
    }
    // The cornea's center, its apex, and the two rotation axes.
    {
      dot(c1, 0.0, (hot == EyePart::CorneaCenter || hot == EyePart::CorneaRadius) ? hot_color : col::kText, 4.0f, false);
      const ImU32 c1_color = (hot == EyePart::CorneaCenter || hot == EyePart::CorneaRadius) ? hot_color : col::kText;
      dl->AddLine(at(c1, -0.03 * R), at(c1, -0.38 * R), col::kTextFaint, 1.0f);  // a leader to its name, clear of the lines about the axis
      label(c1 + 0.03 * R, -0.38 * R, "C1, the cornea's center", c1_color, 1, 2.0f);
      dl->AddLine(at(apex, -0.04 * R), at(apex, 0.04 * R), col::kText, 1.6f);
      label(apex, 0.0, "apex", col::kText, 2, -17.0f);  // above its tick, clear of "optical axis" at the line's end
      auto mark = [&](double x, const char* name) {
        dl->AddCircleFilled(at(x, 0), 4.0f, hot == EyePart::Reach ? hot_color : col::kWarn);
        label(x, 0.0, name, hot == EyePart::Reach ? hot_color : col::kWarn, 2, 8.0f);
      };
      if (d > 0.01) mark(-d, "A");
      mark(0.0, "B");
    }
    // What is hovered, with its size.
    {
      const double below = -0.18 * R, above = 0.18 * R;
      switch (hot) {
        case EyePart::Radius: dimension(0.0, 0.0, globe * std::cos(2.25), globe * std::sin(2.25), "R", globe, "mm"); break;
        case EyePart::PupilDistance: dimension(0.0, below, px, below, "pupil", px, "mm"); break;
        case EyePart::CorneaCenter: dimension(0.0, below, c1, below, "C1", c1, "mm"); break;
        case EyePart::CorneaRadius: dimension(c1, above, apex, above, "cornea's radius", rc, "mm"); break;
        case EyePart::Apex: dimension(0.0, below, apex, below, "apex", apex, "mm"); break;
        case EyePart::LimbusPlane: dimension(0.0, below, limbus_x, below, "limbus plane", limbus_x, "mm"); break;
        case EyePart::PupilOffset: dimension(px, -0.25 * R, limbus_x, -0.25 * R, "pupil offset", limbus_x - px, "mm"); break;
        case EyePart::Iris: dimension(limbus_x, -limbus_r, limbus_x, limbus_r, "iris", pop.iris_mm(), "mm"); break;
        case EyePart::PupilSize: dimension(px, -0.5 * pop.mm(pop.pupil_max), px, 0.5 * pop.mm(pop.pupil_max), "pupil, largest", pop.mm(pop.pupil_max), "mm"); break;
        case EyePart::Kappa: break;  // the visual axis itself is lit
        case EyePart::Reach:
          if (d > 0.01) dimension(-d, below, 0.0, below, "A to B", d, "mm");
          break;
        case EyePart::LensDepth: dimension(lens_front, above, apex, above, "lens depth", pop.mm(optics.lens_depth), "mm"); break;
        case EyePart::LensThickness: dimension(lens_back, below, lens_front, below, "lens thickness", pop.mm(optics.lens_thickness), "mm"); break;
        case EyePart::LensFront: dimension(lens_front - rf, 0.0, lens_front, 0.0, "front radius", rf, "mm"); break;
        case EyePart::LensBack: dimension(lens_back, 0.0, c4, 0.0, "back radius", rb, "mm"); break;
        case EyePart::C1toC4: dimension(c1, below, c4, below, "C1 to C4", c4 - c1, "mm"); break;
        case EyePart::None: break;
      }
    }
    // The scale: 5 mm, or 1 mm for a small eye.
    {
      const double bar = (R < 6.0) ? 1.0 : 5.0;
      const ImVec2 a(origin.x + 14.0f, origin.y + size.y - 34.0f), b(a.x + static_cast<float>(bar) * scale, a.y);
      dl->AddLine(a, b, col::kTextDim, 2.0f);
      char text[32];
      std::snprintf(text, sizeof text, "%.0f mm", bar);
      dl->AddText(ImVec2(a.x, a.y + 4.0f), col::kTextDim, text);
    }
    dl->AddText(ImVec2(origin.x + 14.0f, origin.y + 8.0f), col::kTextDim, "From above, front to the right");
    dl->PopClipRect();
    ImGui::PushTextWrapPos(origin.x + size.x - ImGui::GetWindowPos().x);
    char legend[760];
    std::snprintf(legend, sizeof legend,
                  "B and A: the eye turns up and down about B, aside about A (%.2f mm apart). The globe is the sclera's sphere about B, of radius R (%.1f mm); "
                  "the cornea's sphere, with its center C1, meets it in the limbus's ring, whose plane holds the iris, with the pupil as the camera sees it a "
                  "little behind (hover a number to see it). C4: the center of the lens's back surface, P4's mirror. Grey: the optical axis, through the "
                  "pupil's center and the cornea's apex. Green: the visual axis, from the fovea through the pupil, %.1f deg from it.",
                  d, globe, pop.kappa_h_deg);
    ui::caption("%s", legend);
    ImGui::PopTextWrapPos();
  }

  /// The portrait of `pop` (oi::render_eye_portrait), drawn again on a thread when the population changed, one at a time: the picture that is
  /// there stays until the new one is ready. Returns the texture's size once there is one (0 before), and how it is drawn.
  void request_eye_portrait(const oi::EyePopulation& pop, const std::string& text) {
    {
      std::lock_guard lock(eye_portrait_mutex_);
      eye_portrait_.wanted = text;
      if (eye_portrait_.fresh) {
        const oi::GrayImage& g = eye_portrait_.gray;
        eye_portrait_.texture.rgba.resize(g.pixels.size() * 4);
        for (std::size_t i = 0; i < g.pixels.size(); ++i) {
          eye_portrait_.texture.rgba[4 * i] = eye_portrait_.texture.rgba[4 * i + 1] = eye_portrait_.texture.rgba[4 * i + 2] = g.pixels[i];
          eye_portrait_.texture.rgba[4 * i + 3] = 255;
        }
        eye_portrait_.texture.upload(g.width, g.height);
        eye_portrait_.fresh = false;
      }
      if (eye_portrait_.wanted == eye_portrait_.fetched) return;
    }
    if (eye_portrait_busy_) return;
    if (eye_portrait_thread_.joinable()) eye_portrait_thread_.join();
    eye_portrait_busy_ = true;
    eye_portrait_thread_ = std::thread([this, pop, text] {
      oi::GrayImage image = oi::render_eye_portrait(pop);
      std::lock_guard lock(eye_portrait_mutex_);
      eye_portrait_.fetched = text;
      if (!image.empty()) {
        eye_portrait_.gray = std::move(image);
        eye_portrait_.fresh = true;
      }
      eye_portrait_busy_ = false;
    });
  }

  /// Settings, Eye model (the PI, 2026-11-24): the kind of eye the subject has, chosen from the database that ships with OpenIris
  /// (populations/eye-models.json); on the left the eye drawn, on the right its numbers, each with its typical value and its spread side by
  /// side, in millimeters, degrees and ratios, never as the fractions of the eyeball's radius they are kept as (PLUGINS-SPEC 8.5.4):
  /// changing the radius moves every part with it. A change makes a copy, "<kind> (edited)", kept whole in the profile
  /// (`subject.population_edited`), so it opens the same wherever the profile goes.
  void draw_eye_model_tab() {
    const bool allowed = can("settings.set");
    const oi::Value chosen_value = value_of(oi::kSubjectPopulation);
    const std::string chosen = std::holds_alternative<std::string>(chosen_value) ? std::get<std::string>(chosen_value) : std::string("human");
    const oi::EyePopulation pop = oi::population_of(*client_->settings()->snapshot());
    const bool edited = chosen == oi::kEditedPopulation && pop.based_on != "";
    const oi::EyeShape shape = pop.shape();
    eye_hot_next_ = EyePart::None;

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float left_w = profile_drawing_width(avail);
    // On the left: the eye, drawn, and under it both eyes of this kind, rendered from the front looking at infinity (the PI, 2026-11-24).
    ImGui::BeginChild("##eyeleft", ImVec2(left_w, 0));
    const std::string population_text = pop.to_json().dump();
    request_eye_portrait(pop, population_text);
    // The picture is as wide as the column lets it, but no taller than a third of what the tab shows: the drawing above it gets the rest.
    float aspect = 0.42f;  // the picture's shape until one is drawn (render_eye_portrait: 0.42 as high as wide)
    {
      std::lock_guard lock(eye_portrait_mutex_);
      if (eye_portrait_.texture.id != 0 && eye_portrait_.texture.width > 0) {
        aspect = static_cast<float>(eye_portrait_.texture.height) / static_cast<float>(eye_portrait_.texture.width);
      }
    }
    const float portrait_h = std::min((left_w - 4.0f) * aspect, std::max(140.0f, avail.y * 0.34f));
    const float portrait_w = portrait_h / aspect;
    {
      const ImVec2 diagram0 = ImGui::GetCursorScreenPos();
      const ImVec2 diagram_size(left_w - 4.0f, std::max(260.0f, std::min(avail.y - portrait_h - 120.0f, left_w * 0.9f)));
      draw_eye_diagram(pop, diagram_size);
      corner_help(diagram0, diagram_size.x,
                  "The kind of eye the subject has: where a calibration starts the eye, and how far it may move each of its parts. The eye is "
                  "one size, and every part is kept in proportion to it, so typing the globe's radius scales them all; change another part and "
                  "only it changes, except the cornea's center, which follows the cornea and the iris so that the globe keeps its radius. "
                  "Hover a number to see it in the drawing. Changes make a copy, kept with the profile.");
    }
    ImGui::Spacing();
    {
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      const ImVec2 size(portrait_w, portrait_h);
      ImGui::Dummy(size);
      ImDrawList* dl = ImGui::GetWindowDrawList();
      std::lock_guard lock(eye_portrait_mutex_);
      if (eye_portrait_.texture.id != 0 && eye_portrait_.texture.width > 0) {
        dl->AddImage(eye_portrait_.texture.im(), p0, ImVec2(p0.x + size.x, p0.y + size.y));
      } else {
        dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), col::kField, 4.0f);
        dl->AddText(nullptr, 0, ImVec2(p0.x + 8, p0.y + 8), col::kTextDim, "Drawing\xE2\x80\xA6");
      }
      dl->AddRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), col::kBorder, 4.0f);
      corner_help(p0, size.x,
                  "Both eyes of this kind from the front (the subject's left on the right), looking at infinity, with a light just below the "
                  "camera; drawn by the renderer from these numbers. The lids, the lashes and the face are Le Grand's, scaled with the eye.");
    }
    ImGui::EndChild();
    profile_splitter(avail, left_w);
    ImGui::BeginChild("##eyeright");

    // The kind: the database's, and the copy, if there is one.
    ImGui::BeginDisabled(!allowed);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Kind of eye");
    ImGui::SameLine(0, 10);
    ImGui::SetNextItemWidth(320);
    if (ImGui::BeginCombo("##kind", pop.name.c_str())) {
      for (const std::string& name : oi::EyePopulations::instance().names()) {
        if (ImGui::Selectable(name.c_str(), chosen == name)) set_setting(oi::kSubjectPopulation, name);
      }
      const oi::Value text = value_of(oi::kSubjectPopulationEdited);
      if (std::holds_alternative<std::string>(text) && !std::get<std::string>(text).empty()) {
        try {
          const oi::EyePopulation kept = oi::EyePopulation::from_json(oi::Json::parse(std::get<std::string>(text)));
          if (ImGui::Selectable(kept.name.c_str(), chosen == oi::kEditedPopulation)) set_setting(oi::kSubjectPopulation, std::string(oi::kEditedPopulation));
        } catch (const std::exception&) {
        }
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    if (!pop.description.empty()) ui::caption("%s", pop.description.c_str());
    if (!eye_edit_error_.empty()) ImGui::TextColored(col::vec(col::kBad), "Not changed: %s", eye_edit_error_.c_str());
    if (edited) {
      ImGui::AlignTextToFramePadding();
      ui::caption("A copy of %s with changes.", pop.based_on.c_str());
      ImGui::SameLine(0, 12);
      if (ui::icon_button("reset_eye", Icon::None, ("Reset to " + pop.based_on).c_str(), Tone::Ghost, allowed)) {
        set_setting(oi::kSubjectPopulation, pop.based_on);
        set_setting(oi::kSubjectPopulationEdited, std::string());
      }
    }
    ImGui::Spacing();

    // A change: the kind's own, or the copy's, with the one number changed; kept whole.
    auto change = [&](const std::function<void(oi::EyePopulation&)>& apply) {
      oi::EyePopulation p = chosen == oi::kEditedPopulation ? pop : oi::edited_copy_of(pop);
      apply(p);
      try {  // a number the entry would refuse (a lens radius under the pupil's) is not taken, and says why
        (void)oi::EyePopulation::from_json(p.to_json());
      } catch (const std::exception& e) {
        eye_edit_error_ = e.what();
        return;
      }
      eye_edit_error_.clear();
      set_setting(oi::kSubjectPopulationEdited, p.to_json().dump());
      if (chosen != oi::kEditedPopulation) set_setting(oi::kSubjectPopulation, std::string(oi::kEditedPopulation));
    };
    // One number and its spread side by side: the label, the typical value, ± how far a calibration may move it; what it says when hovered.
    // `sd_shared`: the spread belongs to a pair (kappa's), drawn on both rows.
    struct Range {
      double lo, hi;
    };
    auto row = [&](const char* label, EyePart part, double mean, Range mean_range, double sd, Range sd_range, const char* unit, int decimals, const char* help,
                   const std::function<void(oi::EyePopulation&, double)>& set_mean, const std::function<void(oi::EyePopulation&, double)>& set_sd) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(label);
      if (ImGui::IsItemHovered()) {
        ui::tooltip("%s", help);
        eye_hot_next_ = part;
      }
      char format[24], sd_format[24];
      std::snprintf(format, sizeof format, "%%.%df %s", decimals, unit);
      std::snprintf(sd_format, sizeof sd_format, "\xC2\xB1 %%.%df %s", decimals, unit);
      ImGui::PushID(label);
      ImGui::BeginDisabled(!allowed);
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      double v = mean;
      if (ImGui::DragScalar("##mean", ImGuiDataType_Double, &v, static_cast<float>((mean_range.hi - mean_range.lo) / 400.0), &mean_range.lo, &mean_range.hi, format)) {
        change([&](oi::EyePopulation& p) { set_mean(p, v); });
      }
      if (ImGui::IsItemHovered() || ImGui::IsItemActive()) eye_hot_next_ = part;
      ImGui::TableNextColumn();
      if (set_sd) {  // an index has no spread
        ImGui::SetNextItemWidth(-FLT_MIN);
        double s = sd;
        if (ImGui::DragScalar("##sd", ImGuiDataType_Double, &s, static_cast<float>((sd_range.hi - sd_range.lo) / 400.0), &sd_range.lo, &sd_range.hi, sd_format)) {
          change([&](oi::EyePopulation& p) { set_sd(p, s); });
        }
        if (ImGui::IsItemHovered() || ImGui::IsItemActive()) eye_hot_next_ = part;
      }
      ImGui::EndDisabled();
      ImGui::PopID();
    };

    // A number that follows from the others, shown and not set: dim, with the part it is lit on the drawing.
    auto derived = [&](const char* label, EyePart part, double value, const char* unit, int decimals, const char* help) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%s", label);
      bool over = ImGui::IsItemHovered();
      if (over) ui::tooltip("%s", help);
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%.*f %s", decimals, value, unit);
      over = over || ImGui::IsItemHovered();
      if (over) eye_hot_next_ = part;
      ImGui::TableNextColumn();
    };
    // A number that follows from the others but whose spread is typed: its value dim, the spread to set.
    auto derived_spread = [&](const char* label, EyePart part, double value, double sd, Range sd_range, const char* unit, int decimals, const char* help,
                              const std::function<void(oi::EyePopulation&, double)>& set_sd) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%s", label);
      bool over = ImGui::IsItemHovered();
      if (over) ui::tooltip("%s", help);
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%.*f %s", decimals, value, unit);
      over = over || ImGui::IsItemHovered();
      ImGui::TableNextColumn();
      char format[24];
      std::snprintf(format, sizeof format, "\xC2\xB1 %%.%df %s", decimals, unit);
      ImGui::PushID(label);
      ImGui::BeginDisabled(!allowed);
      ImGui::SetNextItemWidth(-FLT_MIN);
      double s = sd;
      if (ImGui::DragScalar("##sd", ImGuiDataType_Double, &s, static_cast<float>((sd_range.hi - sd_range.lo) / 400.0), &sd_range.lo, &sd_range.hi, format)) {
        change([&](oi::EyePopulation& p) { set_sd(p, s); });
      }
      if (ImGui::IsItemHovered() || ImGui::IsItemActive()) over = true;
      ImGui::EndDisabled();
      ImGui::PopID();
      if (over) eye_hot_next_ = part;
    };

    if (ImGui::BeginTable("##eyenumbers", 3, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
      ImGui::TableSetupColumn("typical", ImGuiTableColumnFlags_WidthStretch, 0.27f);
      ImGui::TableSetupColumn("spread", ImGuiTableColumnFlags_WidthStretch, 0.27f);
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TableNextColumn();
      ui::caption("Typical");
      ImGui::TableNextColumn();
      ui::caption("\xC2\xB1 how far a calibration may move it");
      auto header = [&](const char* text) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Spacing();
        ImGui::TextColored(col::vec(col::kTextDim), "%s", text);
      };
      header("Size (all follow R)");
      row("Globe's radius, R", EyePart::Radius, pop.globe_radius_mm(), {0.5, 30.0}, pop.globe_radius_mm() * pop.radius_sd_rel, {0.0, 10.0}, "mm", 2,
          "The radius of the globe, the sclera's sphere about B (the center the eye turns up and down about), without the cornea. Typing it scales the whole eye: "
          "every part below with it, the cornea's center too. Nothing else changes it: the cornea's center follows the cornea and the iris.",
          [](oi::EyePopulation& p, double v) { p.radius_mm = v; },
          [](oi::EyePopulation& p, double v) { p.radius_sd_rel = v / p.radius_mm; });
      row("Iris width", EyePart::Iris, 2 * pop.mm(pop.iris_radius), {0.5, 40.0}, 2 * pop.sd_mm(pop.iris_radius), {0.0, 5.0}, "mm", 2,
          "The iris, white to white: the ring where the cornea's sphere meets the globe. A wider iris moves the cornea's center, not R. Its plane, the limbus's, holds the "
          "iris and the pupil, C1 + sqrt(cornea radius\xC2\xB2 \xE2\x88\x92 (iris/2)\xC2\xB2) from B. Its spread is how well it tells the eye's distance when a hand places the eye.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.iris_radius, v / 2); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.iris_radius, v / 2); });
      row("Cornea's radius", EyePart::CorneaRadius, pop.mm(pop.cornea_radius), {0.2, 20.0}, pop.sd_mm(pop.cornea_radius), {0.0, 5.0}, "mm", 2,
          "The radius of the cornea's sphere, about C1. The cornea's center moves to keep the sphere through the iris's ring on the globe, and the apex and the limbus's plane "
          "with it; R does not change.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.cornea_radius, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.cornea_radius, v); });
      derived_spread("Cornea's center, C1, from B", EyePart::CorneaCenter, pop.mm(pop.cornea_offset), pop.sd_mm(pop.cornea_offset), {0.0, 10.0}, "mm", 2,
                     "From B to C1, the center of the cornea's sphere. It follows the globe's radius, the cornea's radius and the iris's width (the cornea's sphere goes through the "
                     "iris's ring on the globe), so it is not typed; its spread is how far a calibration may move it. The apex is this plus the cornea's radius.",
                     [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.cornea_offset, v); });
      row("Pupil, behind the limbus plane", EyePart::PupilOffset, pop.mm(pop.pupil_offset), {-3.0, 5.0}, pop.sd_mm(pop.pupil_offset), {0.0, 3.0}, "mm", 2,
          "How far behind the limbus's plane (the iris's) the pupil as the camera sees it is: the cornea's image of the pupil, in front of the real one, which is "
          "about a millimeter behind the limbus's plane. 0 puts the pupil in the iris's plane.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.pupil_offset, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.pupil_offset, v); });
      row("Distance between the eyes", EyePart::None, pop.mm(pop.eye_distance), {3.0, 400.0}, pop.sd_mm(pop.eye_distance), {0.0, 50.0}, "mm", 1,
          "From the center of one eyeball to the other's. It follows the radius too: change it after the radius to set it.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.eye_distance, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.eye_distance, v); });
      row("Pupil, smallest", EyePart::PupilSize, pop.mm(pop.pupil_min), {0.05, 30.0}, pop.sd_mm(pop.pupil_min), {0.0, 5.0}, "mm", 2, "The smallest the pupil gets.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.pupil_min, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.pupil_min, v); });
      row("Pupil, largest", EyePart::PupilSize, pop.mm(pop.pupil_max), {0.1, 40.0}, pop.sd_mm(pop.pupil_max), {0.0, 5.0}, "mm", 2, "The largest the pupil gets.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.pupil_max, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.pupil_max, v); });
      const double pupil_radius = 0.5 * pop.mm(pop.pupil_max) + 0.05;
      header("Lens, for P4 (follows R)");
      row("Lens front, behind the apex", EyePart::LensDepth, pop.mm(pop.optics.lens_depth), {0.0, 30.0}, pop.sd_mm(pop.optics.lens_depth), {0.0, 5.0}, "mm", 2,
          "How far the front of the lens is behind the cornea's apex.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.optics.lens_depth, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.optics.lens_depth, v); });
      row("Lens thickness", EyePart::LensThickness, pop.mm(pop.optics.lens_thickness), {0.1, 30.0}, pop.sd_mm(pop.optics.lens_thickness), {0.0, 5.0}, "mm", 2,
          "From the front of the lens to the back.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.optics.lens_thickness, v); }, [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.optics.lens_thickness, v); });
      row("Lens front surface's radius", EyePart::LensFront, pop.mm(pop.optics.lens_front_radius), {pupil_radius, 60.0}, pop.sd_mm(pop.optics.lens_front_radius), {0.0, 10.0},
          "mm", 2, "The radius of the lens's front surface: more than the largest pupil's, so the rays through the pupil meet it.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.optics.lens_front_radius, v); },
          [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.optics.lens_front_radius, v); });
      row("Lens back surface's radius", EyePart::LensBack, pop.mm(pop.optics.lens_back_radius), {pupil_radius, 60.0}, pop.sd_mm(pop.optics.lens_back_radius), {0.0, 10.0},
          "mm", 2, "The radius of the lens's back surface, whose center, C4, is where P4's mirror is: more than the largest pupil's.",
          [](oi::EyePopulation& p, double v) { p.set_mm(p.optics.lens_back_radius, v); },
          [](oi::EyePopulation& p, double v) { p.set_sd_mm(p.optics.lens_back_radius, v); });
      row("Lens index", EyePart::None, pop.optics.lens_index.mean, {1.01, 2.0}, 0.0, {0.0, 0.0}, "", 3, "The refractive index of the lens's core.",
          [](oi::EyePopulation& p, double v) { p.optics.lens_index.mean = v; }, nullptr);
      row("Lens cortex index", EyePart::None, pop.optics.cortex_index.mean, {1.01, 2.0}, 0.0, {0.0, 0.0}, "", 3,
          "The refractive index of the lens's cortex, its outer layers: what sets how bright P4 is.",
          [](oi::EyePopulation& p, double v) { p.optics.cortex_index.mean = v; }, nullptr);
      header("Follows from the above");
      derived("Limbus plane, from B", EyePart::LimbusPlane, pop.limbus_depth_mm(), "mm", 2,
              "The plane of the ring where the cornea's sphere is as wide as the iris: it holds the iris. C1 + sqrt(cornea radius\xC2\xB2 \xE2\x88\x92 (iris/2)\xC2\xB2).");
      derived("Pupil's distance from B", EyePart::PupilDistance, shape.pupil_distance_mm, "mm", 2,
              "The limbus's plane less the pupil's offset: the size that sets how far the pupil moves when the eye turns.");
      derived("Cornea's apex, from B", EyePart::Apex, shape.apex_mm(), "mm", 2, "The cornea's center plus its radius.");
      derived("C4 from C1", EyePart::C1toC4,
              shape.apex_mm() - pop.mm(pop.optics.lens_depth) - pop.mm(pop.optics.lens_thickness) + pop.mm(pop.optics.lens_back_radius) - shape.cornea_offset_mm, "mm",
              2, "From the center of the cornea's sphere to the center of the lens's back surface: what P4 sits at from P1.");
      header("How the eye turns");
      row("Kappa, horizontal", EyePart::Kappa, pop.kappa_h_deg, {-15.0, 15.0}, pop.kappa_sd_deg, {0.0, 20.0}, "deg", 2, "The visual axis is this far nasal of the optical axis (the pupil's axis). Its spread is kappa's, both ways.",
          [](oi::EyePopulation& p, double v) { p.kappa_h_deg = v; }, [](oi::EyePopulation& p, double v) { p.kappa_sd_deg = v; });
      row("Kappa, vertical", EyePart::Kappa, pop.kappa_v_deg, {-15.0, 15.0}, pop.kappa_sd_deg, {0.0, 20.0}, "deg", 2, "The visual axis is this far above the optical axis (the pupil's axis). Its spread is kappa's, both ways.",
          [](oi::EyePopulation& p, double v) { p.kappa_v_deg = v; }, [](oi::EyePopulation& p, double v) { p.kappa_sd_deg = v; });
      row("Reach up and down over aside", EyePart::Reach, pop.reach_ratio.mean, {0.5, 1.5}, pop.reach_ratio.sd, {0.0, 0.5}, "", 3,
          "How much of the pupil's motion a turn up shows against the same turn aside: 1 turns about one center; below 1 the eye turns about two axes, "
          "the horizontal one deeper. A spread of 0 holds it.",
          [](oi::EyePopulation& p, double v) { p.reach_ratio.mean = v; }, [](oi::EyePopulation& p, double v) { p.reach_ratio.sd = v; });
      ImGui::EndTable();
    }
    eye_hot_ = eye_forced_part_ >= 0 ? static_cast<EyePart>(eye_forced_part_) : eye_hot_next_;
    if (eye_scroll_) ImGui::SetScrollY(ImGui::GetScrollMaxY());
    ImGui::EndChild();
  }

  /// The rig's cameras (PLUGINS-SPEC 8.15): the camera type (one for all of them, the profile's), and how many there are (one added is the
  /// last and takes the declared default camera; the last is the one removed; the type has its own limits). Not while tracking, nor
  /// while a file plays: its cameras are the file's.
  /// What changes how many cameras or lights there are (UI-SPEC 13.3), one shape for both: the limits, whether it can be done now and if not why, the tooltips,
  /// and what adding and removing do. One is added at the end and the last is removed (the others keep their numbers).
  struct CountControl {
    std::string noun;  // "camera", "light"
    int count = 0, fewest = 0, most = 0;
    bool can_edit = false;  // the engine's state, the declaration's `live`, a file playing
    std::string why_not, at_most_tip, at_least_tip, add_tip, remove_tip;
    std::function<void()> add, remove;
  };
  CountControl camera_count_control() {
    CountControl c;
    c.noun = "camera";
    const auto snap = client_->settings()->snapshot();
    if (const int i = snap->index_of(oi::kRigCameras); i >= 0) {
      if (const auto* n = std::get_if<std::int64_t>(&snap->value(i))) c.count = static_cast<int>(*n);
    }
    const auto described = client_->query("source.describe");
    const oi::Json type = described ? described->value("camera_type", oi::Json::object()) : oi::Json::object();
    const std::string title = type.value("title", std::string());
    c.fewest = type.value("min_cameras", 1);
    c.most = type.value("max_cameras", oi::kMaxCameras);
    const bool playing = !stats_.playback.empty();
    c.can_edit = idle() && !busy_ && !playing;
    c.why_not = playing ? "A file is playing: its cameras are the file's." : !idle() ? "Stop tracking to change the cameras." : std::string();
    c.at_most_tip = title + " has at most " + std::to_string(c.most) + (c.most == 1 ? " camera." : " cameras.");
    c.at_least_tip = title + " has at least " + std::to_string(c.fewest) + (c.fewest == 1 ? " camera." : " cameras.");
    c.add_tip = "Adds camera " + std::to_string(c.count) + ", the last, as the default camera: 50 mm from its eye's center, through a mirror.";
    c.remove_tip = "Remove this camera.";
    const int count = c.count;
    c.add = [this, count] { (void)run("settings.set", {{"path", oi::kRigCameras}, {"value", count + 1}}); };
    c.remove = [this, count] { (void)run("settings.set", {{"path", oi::kRigCameras}, {"value", count - 1}}); };
    return c;
  }
  CountControl light_count_control() {
    CountControl c;
    c.noun = "light";
    const auto view = client_->settings();
    const auto snap = view->snapshot();
    const int ci = snap->index_of(oi::kRigLights);
    if (ci < 0) return c;
    const oi::ParamDesc& d = view->descriptors()[static_cast<std::size_t>(ci)];
    c.count = static_cast<int>(as_number(snap->value(ci)));
    c.fewest = 0;
    c.most = oi::kMaxLights;
    // A file that plays can have its lights changed: the way to adjust the rig before reprocessing (a reprocess or a recording running locks them).
    c.can_edit = !setting_locked(d) && !busy_;
    c.why_not = lock_note(d);
    c.at_most_tip = "A rig has at most " + std::to_string(oi::kMaxLights) + " lights (the glints have room for an item per light).";
    c.at_least_tip = "There is no light to remove.";
    c.add_tip = "Adds light " + std::to_string(c.count + 1) + ", the last, where the last one is, pointing at the nearer eye, with the last one's beam.";
    c.remove_tip = "Remove this light.";
    const int count = c.count;
    c.add = [this, snap, count] {
      // A copy of the last one's place and beam, to change: lights usually come in pairs, mirrored. It points at the nearer of the two eyes.
      const std::vector<oi::RigLight> now = oi::rig_shared(*snap).lights;
      oi::RigLight added = now.empty() ? oi::RigLight{} : now.back();
      const oi::RigLight aimed = oi::light_aimed_at_nearest_eye(added.x, added.y, added.z);
      added.yaw = aimed.yaw;
      added.pitch = aimed.pitch;
      const std::string q = oi::light_rig_prefix(count + 1);
      client_->set_together({{oi::kRigLights, std::int64_t{count + 1}}, {q + "x", added.x}, {q + "y", added.y}, {q + "z", added.z},
                             {q + "yaw", added.yaw}, {q + "pitch", added.pitch}, {q + "beam", added.beam}},
                            [this](const oi::Client::Reply& r) {
                              if (!r.ok) notify(r.error, true);
                            });
    };
    c.remove = [this, count] { set_setting(oi::kRigLights, oi::Value(std::int64_t{count - 1})); };
    return c;
  }
  /// The row near the top of the Rig: *Add camera* and *Add light*, greyed at the limits and where the count can't change now, the tooltip saying why.
  /// Add camera and Add light, in a line (over the drawing's corner: what they add is drawn there).
  void draw_rig_add_row() {
    bool first = true;
    for (const CountControl& c : {camera_count_control(), light_count_control()}) {
      if (!first) ImGui::SameLine(0, 4);
      first = false;
      ImGui::PushID(c.noun.c_str());
      if (ui::icon_button("add", Icon::Plus, ("Add " + c.noun).c_str(), Tone::Neutral, c.can_edit && c.count < c.most)) c.add();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("%s", !c.why_not.empty() ? c.why_not.c_str() : c.count >= c.most ? c.at_most_tip.c_str() : c.add_tip.c_str());
      }
      ImGui::PopID();
    }
  }
  /// A Close icon at the top right of the card of camera or light `n` (of `c.count`), on the card's title line, which starts at `x0` and is `width` wide: it removes
  /// the card's, and is greyed where the last is not this one (the others keep their numbers) and as Add is.
  void draw_remove_button(const CountControl& c, int n, float x0, float width) {
    ImGui::SameLine(0, 0);
    ImGui::SetCursorPosX(x0 + width - ImGui::GetFrameHeight());
    const bool last = n == c.count;
    ImGui::PushID("remove");
    if (ui::icon_button("remove", Icon::Close, nullptr, Tone::Ghost, c.can_edit && last && c.count > c.fewest, ImGui::GetFrameHeight())) c.remove();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", !c.why_not.empty()        ? c.why_not.c_str()
                        : !last                   ? ("Only the last " + c.noun + " can be removed: the others keep their numbers.").c_str()
                        : c.count <= c.fewest     ? c.at_least_tip.c_str()
                                                  : c.remove_tip.c_str());
    }
    ImGui::PopID();
  }

  void draw_rig_cameras_card() {
    const auto described = client_->query("source.describe");
    const oi::Json type = described ? described->value("camera_type", oi::Json::object()) : oi::Json::object();
    const std::string title = type.value("title", std::string());
    ui::begin_card("rigcameras", 0, col::kGood);
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("Cameras");
    ImGui::PopFont();
    title_help("One type for all the cameras, chosen with the profile (the start screen's list has a profile for each type).");
    ui::caption("%s", "What every camera shares; each one's own settings are in its card below.");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Camera type");
    ImGui::SameLine(0, 10);
    ImGui::TextColored(col::vec(col::kAccent), "%s", title.empty() ? "none" : title.c_str());
    draw_rig_camera_modes();
    ui::end_card();
    ImGui::Spacing();
  }

  /// The Cameras card's controls of how the cameras run (D585), found by their standards (D538): the mode (a typical frame size and rate
  /// together, from what the source declares: ParamDesc::modes) with Custom after them, which opens the frame rate and one frame size for all
  /// the cameras. A frame size is the size asked of
  /// the camera (`camera.size.*`) or its window's width and height (`camera.roi.width|height`: 0 is the whole sensor).
  void draw_rig_camera_modes() {
    const auto view = client_->settings();
    const auto snap = view->snapshot();
    const auto& descs = view->descriptors();
    const int n = std::min<int>(static_cast<int>(descs.size()), snap->size());
    int rate = -1, trigger = -1;
    struct Size {
      int camera, width = -1, height = -1;
      bool window = false;
    };
    std::vector<Size> sizes;
    std::map<int, std::array<int, 4>> found;  // per camera: the asked size's width and height, the window's width and height
    for (int i = 0; i < n; ++i) {
      const auto& d = descs[static_cast<std::size_t>(i)];
      if (d.standard.empty() || !in_use(d.path)) continue;
      if (d.standard == "source.frame_rate") rate = i;
      else if (d.standard == "source.trigger") trigger = i;
      else if (const int camera = camera_of_setting(d.path); camera >= 0) {
        static constexpr const char* kStandards[4] = {"camera.size.width", "camera.size.height", "camera.roi.width", "camera.roi.height"};
        for (int k = 0; k < 4; ++k) {
          if (d.standard != kStandards[k]) continue;
          found.try_emplace(camera, std::array<int, 4>{-1, -1, -1, -1}).first->second[static_cast<std::size_t>(k)] = i;
        }
      }
    }
    for (const auto& [camera, f] : found) {  // the size asked for wins over the window
      if (f[0] >= 0 && f[1] >= 0) sizes.push_back({camera, f[0], f[1], false});
      else if (f[2] >= 0 && f[3] >= 0) sizes.push_back({camera, f[2], f[3], true});
    }
    auto number = [&](int i) { return as_number(snap->value(i)); };
    const std::vector<oi::CameraMode>* modes = rate >= 0 ? &descs[static_cast<std::size_t>(rate)].modes : nullptr;
    if (!ImGui::BeginTable("##rigmodes", 2, ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
    bool custom = true;
    if (modes && !modes->empty() && !sizes.empty()) {
      // The mode in use: the one every camera's size and the rate match.
      int current = -1;
      for (std::size_t m = 0; m < modes->size() && current < 0; ++m) {
        bool same = std::abs(number(rate) - (*modes)[m].frame_rate) < 1e-6;
        for (const auto& z : sizes) same = same && number(z.width) == (*modes)[m].width && number(z.height) == (*modes)[m].height;
        if (same) current = static_cast<int>(m);
      }
      custom = current < 0 || rig_mode_custom_;
      auto label = [](const oi::CameraMode& m) {
        char text[64];
        std::snprintf(text, sizeof text, "%d \xC3\x97 %d at %g Hz", m.width, m.height, m.frame_rate);
        return std::string(text);
      };
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "Mode");
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      const bool locked = setting_locked(descs[static_cast<std::size_t>(rate)]);
      ImGui::BeginDisabled(locked);
      if (ImGui::BeginCombo("##mode", custom ? "Custom" : label((*modes)[static_cast<std::size_t>(current)]).c_str())) {
        for (std::size_t m = 0; m < modes->size(); ++m) {
          if (!ImGui::Selectable(label((*modes)[m]).c_str(), !custom && static_cast<int>(m) == current)) continue;
          std::vector<std::pair<std::string, oi::Value>> list;
          list.emplace_back(descs[static_cast<std::size_t>(rate)].path, (*modes)[m].frame_rate);
          for (const auto& z : sizes) {
            list.emplace_back(descs[static_cast<std::size_t>(z.width)].path, std::int64_t{(*modes)[m].width});
            list.emplace_back(descs[static_cast<std::size_t>(z.height)].path, std::int64_t{(*modes)[m].height});
          }
          client_->set_together(list, [this](const oi::Client::Reply& r) {
            if (!r.ok) notify(r.error, true);
          });
          rig_mode_custom_ = false;
        }
        if (ImGui::Selectable("Custom", custom)) rig_mode_custom_ = true;
        ImGui::EndCombo();
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("Frame size and frame rate together, as the camera type offers them. Custom sets each as a number; a camera gives the nearest it has.%s",
                    locked ? "\nThe frame rate can't change while tracking." : "");
      }
    }
    if (custom || !modes || modes->empty() || sizes.empty()) {
      if (rate >= 0) draw_setting_row(descs[static_cast<std::size_t>(rate)], snap->value(rate), "Frame rate");
      if (!sizes.empty()) {  // one size for every camera (they share the mode): the first camera's is shown, an edit sets all
        const Size& z = sizes.front();
        ImGui::PushID("framesize");
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(col::vec(col::kTextDim), "Frame size");
        ImGui::TableNextColumn();
        const float box = (ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize("\xC3\x97").x - 2 * ImGui::GetStyle().ItemInnerSpacing.x) / 2;
        for (const int part : {0, 1}) {
          const int i = part == 0 ? z.width : z.height;
          const auto& d = descs[static_cast<std::size_t>(i)];
          if (part == 1) {
            ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(col::vec(col::kTextDim), "\xC3\x97");
            ImGui::SameLine(0, ImGui::GetStyle().ItemInnerSpacing.x);
          }
          ImGui::PushID(part);
          ImGui::SetNextItemWidth(box);
          ImGui::BeginDisabled(setting_locked(d));
          std::int64_t v = static_cast<std::int64_t>(number(i));
          const std::int64_t lo = static_cast<std::int64_t>(d.min), hi = d.min < d.max ? static_cast<std::int64_t>(d.max) : std::numeric_limits<std::int32_t>::max();
          if (ImGui::DragScalar("##size", ImGuiDataType_S64, &v, 1.0f, &lo, &hi, v == 0 && z.window ? "whole" : "%lld", ImGuiSliderFlags_AlwaysClamp)) {
            std::vector<std::pair<std::string, oi::Value>> list;
            for (const auto& other : sizes) list.emplace_back(descs[static_cast<std::size_t>(part == 0 ? other.width : other.height)].path, v);
            client_->set_together(list, [this](const oi::Client::Reply& r) {
              if (!r.ok) notify(r.error, true);
            });
          }
          ImGui::EndDisabled();
          if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ui::tooltip("%s\nThe same for every camera. Drag a number sideways, or double-click it to type.%s", d.help.c_str(),
                        z.window ? "\nThe window of the sensor the camera sends; 0 is the whole sensor." : "");
          }
          ImGui::PopID();
        }
        ImGui::PopID();
      }
    }
    // Whether several cameras are triggered together or free running, for a source that can say (the standard, D585).
    if (trigger >= 0 && cameras().size() > 1) draw_setting_row(descs[static_cast<std::size_t>(trigger)], snap->value(trigger), "Camera sync");
    ImGui::EndTable();
  }

  /// A small (?) after a card's title: the card's explanation, shown while the pointer is on it.
  void title_help(const char* text) {
    ImGui::SameLine(0, 8);
    ImGui::TextColored(col::vec(col::kTextFaint), "(?)");
    if (ImGui::IsItemHovered()) ui::tooltip("%s", text);
  }

  /// Settings, Rig: each camera's place, lens and mirror, and what they share (the lights, the
  /// eyes' distance), part of the profile (PLUGINS-SPEC 8.9); the screen the targets are shown on;
  /// and what each camera would see, drawn.
  void draw_rig_tab(bool can_change) {
    oi::RigShared shared;
    const auto cams = rig_cameras(shared);
    if (!rig_real_previews_) request_rig_previews(cams, shared);
    const oi::Display display = client_->display();
    const std::vector<oi::FrameRef> live = running() ? display.frames : std::vector<oi::FrameRef>{};
    const auto descs = client_->settings()->descriptors();
    const auto snap = client_->settings()->snapshot();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float left_w = profile_drawing_width(avail);
    // On the left: the drawing, as tall as the column shows but a line, and under it what every
    // camera would see, scrolled to (the PI: keep the drawing large, "ok if we have to scroll to see
    // the eye previews"). Ctrl (Cmd) and the wheel over the drawing zoom it; the wheel alone scrolls the column.
    ImGui::BeginChild("##rigleft", ImVec2(left_w, 0));
    // A camera calibration's tool takes the place of the drawing and the previews while it is open (D573).
    const bool tool = grid_cal_.open || (cams_.open && !iris_popup_);
    if (tool) {
      if (cams_.open) {
        draw_cameras_iris();
      } else {
        draw_cameras_grid();
      }
    } else {
      const float drawing_h = std::max(360.0f, ImGui::GetContentRegionAvail().y - 2 * ImGui::GetTextLineHeightWithSpacing());
      ImGui::BeginChild("##rigview", ImVec2(left_w, drawing_h), ImGuiChildFlags_FrameStyle,
                        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
      const ImVec2 view0 = ImGui::GetCursorScreenPos();
      draw_rig_3d(cams, shared, ImGui::GetContentRegionAvail());
      // Buttons to find the view again, over its corner (a zoom or a turn can lose it).
      {
        struct Preset {
          const char* name;
          float yaw, pitch;
          const char* tip;
        };
        static constexpr Preset kViews[] = {{"Reset", 35.0f, 20.0f, "The view it opens with, all of it in sight."},
                                            {"Front", 0.0f, 0.0f, "From in front of the subject: its left on the right."},
                                            {"Side", 90.0f, 0.0f, "From the subject's left: forward to the right."},
                                            {"Top", 0.0f, 89.0f, "From above: forward down."}};
        ImGui::SetCursorScreenPos(ImVec2(view0.x + 8, view0.y + 8));
        for (const auto& v : kViews) {
          ImGui::PushID(v.name);
          if (ui::icon_button("view", Icon::None, v.name, Tone::Neutral)) {
            rig_yaw_ = v.yaw;
            rig_pitch_ = v.pitch;
            rig_zoom_ = 1;  // each one shows all of it
            rig_target_set_ = false;
          }
          if (ImGui::IsItemHovered()) ui::tooltip("%s", v.tip);
          ImGui::PopID();
          ImGui::SameLine(0, 4);
        }
        // Zoom in and out, about the middle of the view (Ctrl and the wheel zoom about the pointer).
        ImGui::SameLine(0, 8);
        if (ui::icon_button("zoom_out", Icon::None, "\xE2\x88\x92", Tone::Neutral)) rig_zoom_ = std::clamp(rig_zoom_ / 1.25f, 0.2f, 40.0f);
        if (ImGui::IsItemHovered()) ui::tooltip("Zoom out (Ctrl and the wheel zoom too).");
        ImGui::SameLine(0, 4);
        if (ui::icon_button("zoom_in", Icon::None, "+", Tone::Neutral)) rig_zoom_ = std::clamp(rig_zoom_ * 1.25f, 0.2f, 40.0f);
        if (ImGui::IsItemHovered()) ui::tooltip("Zoom in (Ctrl and the wheel zoom too).");
        ImGui::SameLine(0, 16);
        draw_rig_add_row();
      }
      ImGui::EndChild();
      draw_rig_views(cams, shared, left_w, live);
    }
    ImGui::EndChild();
    profile_splitter(avail, left_w);
    ImGui::BeginChild("##rigcards");
    auto rows = [&](const char* id, const std::vector<std::string>& paths, size_t cut) {
      if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return;
      ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
      ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
      for (const auto& path : paths) {
        const int i = snap->index_of(path);
        if (i < 0 || i >= static_cast<int>(descs.size())) continue;
        draw_setting_row(descs[static_cast<std::size_t>(i)], snap->value(i), humanize(path.substr(cut)));
      }
      ImGui::EndTable();
    };
    const CountControl cameras_count = camera_count_control();
    draw_rig_calibration(cams);  // first: it is about all the cameras, as the card under it is
    draw_rig_cameras_card();
    for (const auto& c : cams) {
      ImGui::PushID(c.n);
      if (rig_scroll_to_ == c.n) {  // its view was clicked
        ImGui::SetScrollHereY(0.0f);
        rig_scroll_to_ = -1;
      }
      ui::begin_card("rigcam", 0, col::kGood);
      const float card_x0 = ImGui::GetCursorPosX(), card_width = ImGui::GetContentRegionAvail().x;
      ImGui::PushFont(ui::fonts().title);
      ImGui::TextColored(col::vec(rig_selected_ == c.n ? col::kAccent : col::kText), "Camera %d", c.n);
      ImGui::PopFont();
      ImGui::SameLine(0, 10);
      ImGui::AlignTextToFramePadding();
      ui::caption("%s%s%s", c.name.c_str(), c.name.empty() || c.sees.empty() ? "" : " · ", c.sees.empty() ? "" : ("sees " + c.sees).c_str());
      // What the calibrations start from at each eye it sees (what it would see is under the drawing).
      const std::string at_eye = rig_at_eyes(c, shared);
      if (!at_eye.empty()) ui::caption("%s", at_eye.c_str());
      draw_remove_button(cameras_count, c.n + 1, card_x0, card_width);  // cameras are numbered from 0: the last is count - 1
      const std::string p = oi::camera_rig_prefix(c.n);
      const size_t cut = p.size();
      rows("##place", {p + "fixed_to", p + "mirror", p + "rotation", p + "x", p + "y", p + "z", p + "yaw", p + "pitch", p + "roll"}, cut);
      rows("##lens", {p + "focal_px", p + "sensor_width", p + "sensor_height"}, cut);
      // Its exposure and gain (the source's settings, found by their standards; the Cameras tab has them beside the image too).
      if (ImGui::BeginTable("##exposure", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
        const int n = std::min<int>(static_cast<int>(descs.size()), snap->size());
        for (const char* standard : {"camera.exposure", "camera.gain"}) {
          for (int i = 0; i < n; ++i) {
            const auto& d = descs[static_cast<std::size_t>(i)];
            if (d.standard != standard || camera_of_setting(d.path) != c.n || !in_use(d.path)) continue;
            draw_setting_row(d, snap->value(i), d.standard == "camera.exposure" ? "Exposure" : "Gain");
          }
        }
        ImGui::EndTable();
      }
      // What the camera sends: the source's ROI on it (its size is set here; the Cameras tab moves it).
      if (const auto roi = roi_group(c.n); roi && ImGui::BeginTable("##roi", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
        draw_group_row(*roi);
        ImGui::EndTable();
      }
      if (ImGui::TreeNode("Lens center and distortion")) {
        rows("##distortion", {p + "principal_x", p + "principal_y", p + "k1", p + "k2", p + "k3", p + "p1", p + "p2"}, cut);
        ImGui::TreePop();
      }
      ui::end_card();
      ImGui::PopID();
      ImGui::Spacing();
    }
    if (cams.empty()) ui::caption("%s", "No camera.");
    ui::begin_card("rigshared", 0, col::kLight);
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("Lights");
    ImGui::PopFont();
    draw_rig_lights(rows);
    rows("##shared", {oi::kRigLightsFixedTo}, 4);
    ui::end_card();
    ImGui::Spacing();
    ui::begin_card("rigscreen");
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("Screen");
    ImGui::PopFont();
    title_help(source_draws_targets()
                   ? "The source draws the calibration's targets itself, on a flat plane straight ahead: how far it is, so how much the eyes "
                     "converge on them, and how wide it is, so the angles they cover. Part of the profile, with the rig."
                   : "Where the calibration's targets are shown: straight ahead, at this distance, on a display of this width (0: as the "
                     "display reports it). Part of the profile, with the rig.");
    if (source_draws_targets()) {
      rows("##screen", {oi::kRigScreenDistance, oi::kRigScreenWidth}, std::string("rig.screen.").size());
    } else {
      rows("##screen", {oi::kRigScreenMonitor, oi::kRigScreenDistance, oi::kRigScreenWidth}, std::string("rig.screen.").size());
      draw_display_info();
    }
    ui::end_card();
    ImGui::Spacing();
    ui::begin_card("righead");
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted("Head");
    ImGui::PopFont();
    title_help("How far a subject's head may be from where this rig puts it, in each of its six dimensions: the width of the eye model's "
               "prior on it (±, a standard deviation). 0 holds that dimension where the rig puts it. A calibration holds the depth whatever "
               "this says; a correction finds it. Part of the profile, with the rig.");
    if (ImGui::BeginTable("##headtolerance", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.46f);
      ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.54f);
      struct Dimension {
        const char* path;
        const char* label;
      };
      for (const Dimension& d : {Dimension{"x", "Forward (depth)"}, Dimension{"y", "Left"}, Dimension{"z", "Up"},
                                 Dimension{"yaw", "Yaw (turned)"}, Dimension{"pitch", "Pitch (tilted)"}, Dimension{"roll", "Roll"}}) {
        const int i = snap->index_of(std::string(oi::kRigHeadTolerance) + d.path);
        if (i < 0 || i >= static_cast<int>(descs.size())) continue;
        draw_setting_row(descs[static_cast<std::size_t>(i)], snap->value(i), d.label);
      }
      ImGui::EndTable();
    }
    ui::end_card();
    ImGui::Spacing();
    draw_simulation_settings();
    ImGui::EndChild();
  }

  /// Loads a profile, first asking to turn on the plugins it needs that are off (PLUGINS-SPEC 21.4).
  void choose_profile(const oi::ProfileInfo& p) {
    if (!p.needs.empty()) {
      profile_needing_ = p.name;
      ask_profile_needs_ = true;  // asked beside the list it was chosen in (draw_profile_needs_popup)
      return;
    }
    loading_profile_ = p.name;
    in_background("Loading " + p.name + "…", [this, name = p.name] { load_profile_ui(name); });
  }

  /// What a profile needs that's off: "Varjo headsets and Realistic synthetic eyes".
  std::string needs_text(const std::vector<std::string>& needs) {
    std::string out;
    for (std::size_t i = 0; i < needs.size(); ++i) {
      out += (i == 0 ? "" : i + 1 == needs.size() ? " and " : ", ") + plugin_title(needs[i]);
    }
    return out;
  }

  /// A box asking for a profile's name (Save as…, Copy): `done` gets it when OK is pressed. `taken_refused`: a name a profile
  /// already has is not accepted (Copy never overwrites).
  void draw_name_popup(const char* id, const char* action, const std::vector<oi::ProfileInfo>& list, bool taken_refused,
                       const std::function<void(const std::string&)>& done) {
    if (!ImGui::BeginPopup(id)) return;
    ImGui::TextUnformatted("Profile name");
    ImGui::SetNextItemWidth(260);
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const bool enter = ImGui::InputText("##name", profile_name_, sizeof profile_name_, ImGuiInputTextFlags_EnterReturnsTrue);
    bool taken = false;
    for (const auto& p : list) taken = taken || p.name == profile_name_;
    if (taken_refused && taken) ui::caption("A profile has that name.");
    const bool ok = profile_name_[0] != 0 && !(taken_refused && taken);
    if (ui::icon_button("ok", Icon::None, action, Tone::Primary, ok) || (enter && ok)) {
      done(profile_name_);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  /// What a profile holds, read from its content (`profile.read`, D587) and not by loading it: the cameras, lights and display of its
  /// rig, its eye model, and its pipeline's steps, as short lines for the Profiles page. A rig the file does not state is the one its
  /// camera type gives when it is chosen.
  std::vector<std::pair<std::string, std::string>> profile_summary(const oi::Json& profile) {
    std::vector<std::pair<std::string, std::string>> out;
    const oi::Json settings = profile.value("settings", oi::Json::object());
    auto number = [&](const char* path) { return settings.contains(path) && settings[path].is_number() ? settings[path].get<double>() : 0.0; };
    auto text = [&](const char* path) { return settings.contains(path) && settings[path].is_string() ? settings[path].get<std::string>() : std::string(); };
    auto plural = [](int n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };
    // The rig.
    if (settings.contains("rig.cameras")) {
      const int cams = static_cast<int>(number("rig.cameras")), lights = static_cast<int>(number("rig.lights"));
      std::string sees;
      for (int c = 0; c < cams; ++c) {
        const std::string what = text(("rig.camera" + std::to_string(c) + ".sees").c_str());
        sees += (c == 0 ? "" : ", ") + (what.empty() ? std::string("?") : what);
      }
      out.emplace_back("Cameras", plural(cams, "camera", "cameras") + (sees.empty() ? "" : ": " + sees));
      out.emplace_back("Lights", lights == 0 ? "none" : plural(lights, "light", "lights"));
      const double width = number("rig.screen.width"), distance = number("rig.screen.distance");
      char display[96];
      if (width > 0) std::snprintf(display, sizeof display, "%.0f mm wide, %.0f mm away", width, distance);
      else std::snprintf(display, sizeof display, "the monitor's own size, %.0f mm away", distance);
      out.emplace_back("Display", display);
    } else {
      out.emplace_back("Rig", "the cameras and lights its camera type gives when it is chosen");
    }
    // The eye model.
    std::string kind = text("subject.population");
    if (kind == "edited") {
      const oi::Json e = oi::Json::parse(text("subject.population_edited"), nullptr, false);
      kind = e.is_object() ? e.value("based_on", e.value("name", std::string("edited"))) + " (edited)" : "edited";
    }
    if (!kind.empty()) {
      std::string line = kind;
      if (const oi::EyePopulation* pop = oi::EyePopulations::instance().find(text("subject.population"))) {
        char r[64];
        std::snprintf(r, sizeof r, ", globe radius %.1f mm", pop->radius_mm);
        line += r;
      }
      out.emplace_back("Eye model", line);
    }
    // The pipeline: the camera type, then the steps of each part, by title, in the order they run.
    auto title_of = [&](const std::string& id) {
      for (const auto& c : catalog()) {
        if (c.value("id", "") == id) return c.value("name", id);
      }
      return id;
    };
    auto steps = [&](const oi::Json& list) {
      // A step is an ID or an object (oi::steps_from_json reads both, as the engine does).
      std::string t;
      if (!list.is_array()) return t;
      try {
        for (const auto& st : oi::steps_from_json(list, "profile")) t += (t.empty() ? "" : ", ") + title_of(st.component);
      } catch (const std::invalid_argument&) {
        return std::string();  // a list the engine would refuse says nothing here
      }
      return t;
    };
    const std::string type = profile.value("source", oi::Json::object()).value("type", std::string());
    if (const SourceEntry* se = source_entry(type)) out.emplace_back("Source", se->title);
    std::string tracking;
    const oi::Json pipeline = profile.value("pipeline", oi::Json::object());  // held: items() of a temporary would dangle
    for (const auto& [part, list] : pipeline.items()) {
      if (const std::string t = steps(list); !t.empty()) tracking += (tracking.empty() ? "" : ", ") + t;
    }
    out.emplace_back("Tracking", tracking.empty() ? "no steps" : tracking);
    if (const std::string cal = steps(profile.value("calibration", oi::Json::array())); !cal.empty()) out.emplace_back("Calibration", cal);
    if (const std::string an = steps(profile.value("analysis", oi::Json::array())); !an.empty()) out.emplace_back("Analysis", an);
    return out;
  }

  /// Settings · Profiles (UI-SPEC 13.1, the PI 2026-12-02): every profile to choose from, as the Plugins tab lists plugins. On the left a
  /// search and the list by who brings them (the ones started most first); on the right the one selected, whole: its description,
  /// what it needs that is off, how often it was started, and what can be done with it: New, Copy, Export…, Load…, Delete…
  /// (yours). Choosing, which loads a profile, is not possible while tracking: the list can still be read.
  void draw_profiles_tab() {
    const auto list = profiles();
    const std::string current = current_profile();
    if (profiles_selected_.empty() || std::none_of(list.begin(), list.end(), [&](const auto& p) { return p.name == profiles_selected_; })) {
      profiles_selected_ = current;
    }
    const bool can_load = idle() && !busy_;
    const float avail = ImGui::GetContentRegionAvail().x;
    const float list_w = std::clamp(avail * 0.38f, 260.0f, 420.0f);
    frequent_profiles(list, current);  // reads the start counts
    auto starts_of = [&](const std::string& name) { return profile_starts_.value(name, 0); };

    ImGui::BeginChild("##profiles_list", ImVec2(list_w, 0), ImGuiChildFlags_FrameStyle);
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x);
    ImGui::InputTextWithHint("##profiles_search", "Search profiles", profile_search_, sizeof profile_search_);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 3.0f));  // the rows close together: less to scroll
    ImFont* small = ui::fonts().small;
    const float small_px = small->FontSize * ImGui::GetIO().FontGlobalScale;
    // One row: the name (cut to fit, whole in the tip), a note on the right ("in use", "12 starts"); a double click is Use.
    auto row = [&](const oi::ProfileInfo& p, const std::string& note, int section) {
      ImGui::PushID(section);
      ImGui::PushID(p.name.c_str());
      // The radio marks the profile in use; pressing one on another row loads it (what Use was). Not while tracking. Drawn here, one
      // center for the ring and the dot: a ring outlined (the list is as dark as the empty circle), a dot inside it when in use.
      const float line = ImGui::GetTextLineHeight();
      ImGui::BeginDisabled(!can_load);
      if (ImGui::InvisibleButton("##use", ImVec2(line, line)) && p.name != current) choose_profile(p);
      ImGui::EndDisabled();
      {
        const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
        const float r = line * 0.36f;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddCircle(c, r, ImGui::IsItemHovered() && can_load ? col::kText : col::kTextFaint, 0, 1.2f);
        if (p.name == current) dl->AddCircleFilled(c, r * 0.58f, col::kAccent);
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("%s", p.name == current ? "In use." : can_load ? "Use this profile." : "Stop tracking to change the profile.");
      }
      ImGui::SameLine(0, 4);
      if (ImGui::Selectable("##row", p.name == profiles_selected_, ImGuiSelectableFlags_AllowDoubleClick)) {
        profiles_selected_ = p.name;
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && can_load && p.name != current) choose_profile(p);
      }
      const ImVec2 r0 = ImGui::GetItemRectMin(), r1 = ImGui::GetItemRectMax();
      const float pad = ImGui::GetStyle().FramePadding.x;
      const float note_w = note.empty() ? 0.0f : small->CalcTextSizeA(small_px, FLT_MAX, 0, note.c_str()).x + 12;
      const std::string label = p.name + (p.needs.empty() ? std::string() : "  (needs " + needs_text(p.needs) + ")");
      const std::string shown = fit_text(ImGui::GetFont(), ImGui::GetFontSize(), label, r1.x - r0.x - 2 * pad - note_w);
      if (shown != label && ImGui::IsItemHovered()) ui::tooltip("%s", p.name.c_str());
      ImDrawList* dl = ImGui::GetWindowDrawList();
      dl->AddText(ImVec2(r0.x + pad, (r0.y + r1.y - ImGui::GetTextLineHeight()) * 0.5f), col::kText, shown.c_str());
      if (!note.empty()) {
        const float w = small->CalcTextSizeA(small_px, FLT_MAX, 0, note.c_str()).x;
        dl->AddText(small, small_px, ImVec2(r1.x - w - 6, (r0.y + r1.y - small_px) * 0.5f), col::kTextFaint, note.c_str());
      }
      ImGui::PopID();
      ImGui::PopID();
    };
    const bool searching = profile_search_[0] != 0;
    int shown = 0;
    bool first = true;
    for (const auto& g : profile_groups(list)) {
      bool header = false;
      for (const oi::ProfileInfo* p : g.items) {
        if (!profile_matches(*p, profile_search_)) continue;
        if (!header) {
          ui::group_header(g.title.c_str(), first);
          header = true;
          first = false;
        }
        ++shown;
        const int n = starts_of(p->name);
        row(*p, p->name == current ? "in use" : n == 0 ? std::string() : n == 1 ? std::string("1 start") : std::to_string(n) + " starts", 2);
      }
    }
    if (searching && shown == 0) ui::caption("No profile matches \"%s\".", profile_search_);
    ImGui::PopStyleVar();
    ImGui::EndChild();
    ImGui::SameLine(0, 16);

    ImGui::BeginChild("##profile_page", ImVec2(0, 0));
    const oi::ProfileInfo* sel = nullptr;
    for (const auto& p : list) {
      if (p.name == profiles_selected_) sel = &p;
    }
    if (sel != nullptr) {
      const bool active = sel->name == current;
      const bool yours = !sel->built_in;
      ImGui::PushFont(ui::fonts().large);
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(sel->name.c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopFont();
      const std::string brought = sel->name == "As recorded" ? "This recording"
                                  : yours                    ? "Yours (a file in your profiles folder)"
                                  : sel->plugin.empty()      ? "OpenIris 2 (built in)"
                                                             : plugin_title(sel->plugin) + " (built in)";
      ui::caption("%s%s", brought.c_str(), active ? " · in use" : "");
      ImGui::Spacing();
      ImGui::PushTextWrapPos(0);
      if (sel->description.empty()) {
        ui::caption("No description. Write one in Active profile, Details.");
      } else {
        ImGui::TextUnformatted(sel->description.c_str());
      }
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      ui::begin_card("profile_facts");
      auto fact = [](const char* label, const std::string& value) {
        ImGui::TextColored(col::vec(col::kTextDim), "%s", label);
        ImGui::SameLine(120);
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(value.c_str());
        ImGui::PopTextWrapPos();
      };
      if (active) {
        const SourceEntry* s = source_entry(stats_.source);
        fact("Camera type", s != nullptr ? s->title : stats_.source);
      } else {
        fact("Camera type", "shown once it is in use");
      }
      const int n_starts = starts_of(sel->name);
      fact("Started", n_starts == 0 ? "not yet on this computer" : n_starts == 1 ? "1 time" : std::to_string(n_starts) + " times");
      if (!sel->needs.empty()) fact("Needs, off", needs_text(sel->needs) + ": marking it in use asks to turn them on.");
      ui::end_card();
      ImGui::Spacing();
      // What it holds: the rig, the eye model and the pipeline in a few lines each (read again when the selection or the changes move).
      const std::string read_key = sel->name + "|" + current + "|" + std::to_string(unsaved_changes().size()) + "|" + std::to_string(busy_);
      if (read_key != profile_read_key_ || (active && ImGui::GetTime() - profile_read_at_ > 2.0)) {
        profile_read_key_ = read_key;
        profile_read_at_ = ImGui::GetTime();
        try {
          profile_read_ = client_->call("profile.read", {{"name", sel->name}}).at("profile");
        } catch (const std::exception&) {
          profile_read_ = oi::Json();
        }
      }
      if (profile_read_.is_object()) {
        ui::begin_card("profile_summary");
        ui::card_title("What it holds");
        for (const auto& [label, value] : profile_summary(profile_read_)) fact(label.c_str(), value);
        ui::end_card();
        ImGui::Spacing();
      }

      auto width_of = [](const char* label, bool icon) {
        return ImGui::CalcTextSize(label).x + (icon ? ImGui::GetFrameHeight() + 26 : 32);
      };
      auto tip = [&](bool enabled, const char* text, const char* why) {
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ui::tooltip("%s", enabled ? text : why);
      };
      const char* stop = "Stop tracking to change the profile.";
      if (ui::icon_button("new", Icon::Plus, "New", Tone::Neutral, can_load, 0, width_of("New", true))) {
        std::snprintf(profile_name_, sizeof profile_name_, "%s", "My profile");
        ImGui::OpenPopup("New profile");
      }
      tip(can_load, "A new, empty profile: choose its camera type.", stop);
      ImGui::SameLine();
      if (ui::icon_button("copy", Icon::None, "Copy", Tone::Neutral, can_load, 0, width_of("Copy", false))) {
        std::snprintf(profile_name_, sizeof profile_name_, "%s copy", sel->name.c_str());
        ImGui::OpenPopup("Copy profile");
      }
      tip(can_load, "A new profile of yours from this one (the profile in use with the changes not saved yet), loaded; its Data pipeline opens.", stop);
      if (kHaveFileDialog) {
        ImGui::SameLine();
        if (ui::icon_button("export", Icon::None, "Export…", Tone::Neutral, active, 0, width_of("Export…", false))) export_profile_ui();
        tip(active, "Write this profile, with changes not saved yet, to a file to take to another computer.",
            "Only the profile in use is written: mark this one in use first (the circle on its row).");
        ImGui::SameLine();
        if (ui::icon_button("loadfile", Icon::None, "Load…", Tone::Neutral, can_load, 0, width_of("Load…", false))) load_profile_file_ui();
        tip(can_load, "Add a profile from a file to yours, and load it.", stop);
      }
      if (yours) {
        ImGui::SameLine();
        if (ui::icon_button("delete", Icon::None, "Delete…", Tone::Ghost, can_load, 0, width_of("Delete…", false))) ImGui::OpenPopup("Delete");
        tip(can_load, "Remove this profile's file.", stop);
      }
      if (!idle()) {
        ImGui::Spacing();
        ui::caption("%s", stop);
      }
      if (ImGui::BeginPopup("Delete")) {
        ImGui::Text("Delete \"%s\"? Its file is removed.", sel->name.c_str());
        if (ui::icon_button("yes", Icon::None, "Delete", Tone::Danger)) {
          if (run("profile.delete", {{"name", sel->name}})) notify("Profile deleted: " + sel->name);
          ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::icon_button("no", Icon::None, "Cancel", Tone::Ghost)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
      }
    }
    if (sel == nullptr) {
      // The default setup is in use: it is not a profile in the list, so there is nothing to choose, only to make or load one.
      ImGui::PushFont(ui::fonts().large);
      ImGui::TextUnformatted("Default setup (synthetic eyes)");
      ImGui::PopFont();
      ui::caption("In use. It is not a saved profile: Save as… in Active profile keeps it as one of yours.");
      ImGui::Spacing();
      if (ui::icon_button("new", Icon::Plus, "New", Tone::Neutral, can_load, 0, ImGui::CalcTextSize("New").x + ImGui::GetFrameHeight() + 26)) {
        std::snprintf(profile_name_, sizeof profile_name_, "%s", "My profile");
        ImGui::OpenPopup("New profile");
      }
      if (kHaveFileDialog) {
        ImGui::SameLine();
        if (ui::icon_button("loadfile", Icon::None, "Load…", Tone::Neutral, can_load, 0, ImGui::CalcTextSize("Load…").x + 32)) load_profile_file_ui();
      }
      if (!idle()) ui::caption("Stop tracking to change the profile.");
    }
    draw_name_popup("Copy profile", "Copy", list, true, [&](const std::string& name) {
      // Any profile: its content (profile.read; the one in use with its unsaved changes) added under the new name, then loaded.
      try {
        pending_import_ = client_->call("profile.read", {{"name", profiles_selected_}}).at("profile");
        import_profile_ui(name, false);
        profiles_selected_ = name;
        open_settings(static_cast<int>(Tab::Processing));
      } catch (const std::exception& e) {
        notify(e.what(), true);
      }
    });
    draw_new_profile_popup(list);
    draw_profile_needs_popup(list);
    draw_import_clash_popup();
    ImGui::EndChild();
  }

  /// Settings · Active profile (UI-SPEC 13.1, the PI 2026-12-02): the profile in use, edited. A heading with its whole name (the tab's
  /// label is fixed: names are long), how many changes are not saved, and Save and Save as…, which act on what is
  /// being edited; then its four views: Rig, Eye model, Data pipeline and Details. Choosing another profile is in Profiles.
  void draw_active_profile_tab() {
    const auto list = profiles();
    const std::string current = current_profile();
    bool built_in = current.empty();  // the default setup can't be saved over either
    for (const auto& p : list) {
      if (p.name == current) built_in = p.built_in;
    }
    const bool yours = !built_in;
    auto width_of = [](const char* label) { return ImGui::CalcTextSize(label).x + 32; };
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float buttons = width_of("Save") + width_of("Save as…") + gap;
    const float left = ImGui::GetCursorPosX();
    const float full = ImGui::GetContentRegionAvail().x;
    // How many changes are not saved: beside Save, not a row of its own.
    const auto changes = unsaved_changes();
    const std::string note = changes.empty() ? std::string()
                                             : std::to_string(changes.size()) + (changes.size() == 1 ? " change not saved" : " changes not saved");
    const float note_w = note.empty() ? 0.0f : ImGui::CalcTextSize(note.c_str()).x + 24 + gap;
    ImGui::PushFont(ui::fonts().title);
    ImGui::PushTextWrapPos(left + std::max(120.0f, full - buttons - note_w - 2 * gap));
    ImGui::TextUnformatted(current.empty() ? "Default setup (synthetic eyes)" : current.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    if (!note.empty()) {
      ImGui::SameLine(left + full - buttons - note_w);
      ImGui::AlignTextToFramePadding();
      ui::dot_text(col::kWarn, "%s", note.c_str());
    }
    ImGui::SameLine(left + full - buttons);
    if (ui::icon_button("save", Icon::None, "Save", Tone::Neutral, yours, 0, width_of("Save"))) {
      if (run("profile.save", {{"name", current}})) notify("Profile saved: " + current);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(yours ? "Save the changes into this profile."
                        : "Built-in profiles stay as they are: Save as… keeps the changes as a new profile.");
    }
    ImGui::SameLine();
    if (ui::icon_button("saveas", Icon::None, "Save as…", Tone::Neutral, true, 0, width_of("Save as…"))) {
      std::snprintf(profile_name_, sizeof profile_name_, "%s", yours ? current.c_str() : "My profile");
      ImGui::OpenPopup("Save as");
    }
    ImGui::Spacing();
    draw_name_popup("Save as", "Save", list, false, [&](const std::string& name) {
      if (run("profile.save", {{"name", name}})) notify("Profile saved: " + name);
    });

    // Its four views (the PI: "inside the options to see the rig or to see the data pipeline"; Details 2026-12-01).
    const char* views[] = {"Rig", "Eye model", "Data pipeline", "Details"};
    static constexpr Tab kViews[] = {Tab::Rig, Tab::EyeModel, Tab::Processing, Tab::Details};
    int v = 0;
    for (int i = 0; i < 4; ++i) {
      if (kViews[i] == profile_view_) v = i;
    }
    if (ui::segmented("profile_views", views, 4, &v)) profile_view_ = kViews[v];
    profile_view_shown_ = profile_view_;
    ImGui::Spacing();
    ImGui::BeginChild("##view");
    draw_settings_tab(profile_view_);
    ImGui::EndChild();
  }

  /// Export… (UI-SPEC 13, D581): the engine gives the profile's content, this window writes it where the person chooses
  /// (the file is on this computer, the engine may be on another).
  void export_profile_ui() {
    try {
      const auto profile = client_->call("profile.export").at("profile");
      std::string where = choose_path(false, profile.value("name", std::string("profile")) + ".json", {"json"}, true);
      if (where.empty()) return;
      if (fs::path(where).extension() != ".json") where += ".json";
      std::ofstream out(where);
      if (!out) throw std::runtime_error("can't write " + where);
      out << profile.dump(2) << '\n';
      notify("Profile exported: " + where);
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
  }

  /// Load… (D581): reads a profile file and adds it to yours; a name already there is asked about.
  void load_profile_file_ui() {
    const std::string where = choose_path(false, "", {"json"});
    if (where.empty()) return;
    std::ifstream in(where);
    oi::Json j = oi::Json::parse(in, nullptr, false);
    if (!in || !j.is_object()) {
      notify("Can't read " + where + ": it isn't a profile file (JSON).", true);
      return;
    }
    pending_import_ = std::move(j);
    import_clash_ = false;
    import_clash_built_in_ = false;
    if (pending_import_.contains("name") && pending_import_["name"].is_string()) {
      const std::string name = pending_import_["name"];
      for (const auto& p : profiles()) {
        if (p.name != name) continue;
        import_clash_ = true;
        import_clash_built_in_ = p.built_in;
      }
    }
    if (import_clash_) {
      ask_import_clash_ = true;
    } else {
      import_profile_ui("", false);
    }
  }

  /// profile.import then load, as choosing it in the list would (a plugin that's off is asked about).
  void import_profile_ui(const std::string& name, bool replace) {
    try {
      const auto reply = client_->call("profile.import", {{"profile", pending_import_}, {"name", name}, {"replace", replace}});
      oi::ProfileInfo info{reply.at("name").get<std::string>(), "", false, {}};
      for (const auto& p : client_->call("profile.list")) {
        if (p.value("name", std::string()) != info.name) continue;
        for (const auto& n : p.value("needs", oi::Json::array())) info.needs.push_back(n.value("name", ""));
      }
      notify("Profile added: " + info.name);
      choose_profile(info);
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
    pending_import_ = oi::Json();
  }

  /// A profile file whose name is already one of the profiles: Replace (yours only), Keep both, Cancel.
  void draw_import_clash_popup() {
    if (std::exchange(ask_import_clash_, false)) ImGui::OpenPopup("Name taken");
    if (!ImGui::BeginPopupModal("Name taken", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const std::string name = pending_import_.value("name", std::string());
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
    ImGui::Text("There is already a profile named \"%s\"%s.", name.c_str(), import_clash_built_in_ ? ", one that comes with the program" : "");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    std::string other;
    {
      std::set<std::string> taken;
      for (const auto& p : profiles()) taken.insert(p.name);
      for (int i = 2; other.empty() || taken.count(other); ++i) other = name + " " + std::to_string(i);
    }
    if (!import_clash_built_in_) {
      if (ui::icon_button("replace", Icon::None, "Replace", Tone::Danger)) {
        import_profile_ui("", true);
        ImGui::CloseCurrentPopup();
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Overwrite your profile of that name with the one in the file.");
      ImGui::SameLine();
    }
    if (ui::icon_button("keepboth", Icon::None, ("Keep both (as \"" + other + "\")").c_str(), Tone::Primary)) {
      import_profile_ui(other, false);
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("cancelimport", Icon::None, "Cancel", Tone::Ghost)) {
      pending_import_ = oi::Json();
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  /// Settings · Profile · Details (UI-SPEC 13, D580): what the profile is, not how it tracks. Its name (renamed here, yours only),
  /// its description (written here: it is the start screen's hover help; an unsaved change like any other, so a built-in
  /// profile's copy keeps it), and what the person can't change: who brings it and its camera type.
  void draw_profile_details() {
    const auto status = client_->query("profile.status");
    if (!status) return;
    const std::string current = status->value("current", std::string());
    const bool built_in = status->value("built_in", false) || current.empty();
    const std::string live = status->value("description", std::string());
    std::string plugin;
    for (const auto& p : profiles()) {
      if (p.name == current) plugin = p.plugin;
    }
    ImGui::BeginChild("##details");
    ui::begin_card("details_name");
    ui::card_title("Name");
    if (built_in) {
      ImGui::TextUnformatted(current.empty() ? "Default setup" : current.c_str());
      ui::caption(current.empty() ? "The default setup can't be saved over: Save as… keeps its changes as a profile of yours."
                                  : "Built in: it stays as it is. Save as… keeps its changes, and the description written here, "
                                    "as a profile of yours, which can be renamed.");
    } else {
      if (details_name_for_ != current) {
        std::snprintf(details_name_, sizeof details_name_, "%s", current.c_str());
        details_name_for_ = current;
      }
      ImGui::SetNextItemWidth(std::min(360.0f, ImGui::GetContentRegionAvail().x - 120));
      const bool enter = ImGui::InputText("##details_name", details_name_, sizeof details_name_, ImGuiInputTextFlags_EnterReturnsTrue);
      ImGui::SameLine();
      const bool can_rename = details_name_[0] != 0 && current != details_name_;
      if ((ui::icon_button("rename", Icon::None, "Rename", Tone::Neutral, can_rename) || (enter && can_rename)) &&
          run("profile.rename", {{"name", current}, {"new_name", std::string(details_name_)}})) {
        notify("Profile renamed: " + std::string(details_name_));
      }
      ui::caption("Its file is renamed with it.");
    }
    ui::end_card();
    ImGui::Spacing();
    ui::begin_card("details_description");
    ui::card_title("Description");
    ui::caption("What this profile is for, in a few lines. The start screen shows it on hover. Saved with the profile.");
    if (!details_desc_active_ && live != details_desc_) {
      std::snprintf(details_desc_, sizeof details_desc_, "%s", live.c_str());  // the engine's, when not being typed
    }
    ImGui::InputTextMultiline("##details_desc", details_desc_, sizeof details_desc_,
                              ImVec2(-1, ImGui::GetTextLineHeight() * 9), ImGuiInputTextFlags_None);
    details_desc_active_ = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit() && live != details_desc_) {
      run("profile.describe", {{"description", std::string(details_desc_)}});
    }
    ui::end_card();
    ImGui::Spacing();
    ui::begin_card("details_facts");
    ui::card_title("About");
    const SourceEntry* s = source_entry(stats_.source);
    ImGui::TextColored(col::vec(col::kTextDim), "Brought by");
    ImGui::SameLine(110);
    ImGui::TextUnformatted(!built_in ? "You (a file in your profiles folder)"
                           : plugin.empty() ? "OpenIris 2 (built in)"
                                            : (plugin_title(plugin) + " (built in)").c_str());
    ImGui::TextColored(col::vec(col::kTextDim), "Camera type");
    ImGui::SameLine(110);
    ImGui::TextUnformatted(s != nullptr ? s->title.c_str() : stats_.source.c_str());
    ui::end_card();
    ImGui::EndChild();
  }

  /// The question when a profile chosen needs plugins that are off (PLUGINS-SPEC 21.4): turn them
  /// on and load it. Drawn beside each profile list (choose_profile asks for it).
  void draw_profile_needs_popup(const std::vector<oi::ProfileInfo>& list) {
    if (std::exchange(ask_profile_needs_, false)) ImGui::OpenPopup("Turn plugins on");
    if (!ImGui::BeginPopup("Turn plugins on")) return;
    std::vector<std::string> needs;
    for (const auto& p : list) {
      if (p.name == profile_needing_) needs = p.needs;
    }
    const std::string what = needs_text(needs);
    ImGui::Text("\"%s\" needs %s, which %s off on this computer.", profile_needing_.c_str(), what.c_str(),
                needs.size() == 1 ? "is" : "are");
    ImGui::TextUnformatted(needs.size() == 1 ? "Turn it on and load the profile?" : "Turn them on and load the profile?");
    ImGui::Spacing();
    if (ui::icon_button("yes", Icon::None, "Turn on and load", Tone::Primary, idle() && !busy_)) {
      in_background("Loading " + profile_needing_ + "…", [this, name = profile_needing_, needs] {
        for (const auto& n : needs) {
          if (!run("plugins.set", {{"name", n}, {"on", true}})) return;
        }
        load_profile_ui(name);
      });
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("no", Icon::None, "Cancel", Tone::Ghost)) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  void draw_source_card() {
    ui::begin_card("source");
    ui::card_title("Source");
    ui::caption(local() ? "Where the images come from: cameras, or files in their place. You can also drop videos or a "
                          "recording folder on the window."
                        : "Where the images come from. Videos and recordings play only on the engine's computer.");
    ImGui::Spacing();
    if (!stats_.playback.empty()) {
      draw_playback_status();
      ImGui::Spacing();
    }
    const SourceKind current_kind = kind_of(stats_.source);
    // The source is not changed here (the PI, 2026-11-25): it is the profile's, chosen with the profile (the start screen's list
    // has a profile for each kind), and its cameras and lights are the Rig's. This card says which it is. Files dropped on the
    // window or opened (videos, a recording) are set up here, with a way back.
    const bool setting_up_files = source_choice_ == SourceKind::Video || source_choice_ == SourceKind::Recording;
    if (setting_up_files) {
      ImGui::TextUnformatted(source_choice_ == SourceKind::Video ? "Videos instead of the cameras" : "A recording");
      ImGui::SameLine(0, 14);
      if (ui::icon_button("backcams", Icon::None, "Cancel", Tone::Ghost, !busy_)) source_choice_ = current_kind;
    } else if (const SourceEntry* s = source_entry(stats_.source)) {
      // The source in use, as it describes itself (the core's and a plugin's alike).
      ImGui::TextUnformatted(s->title.c_str());
      ui::caption("%s", s->summary.c_str());
    }
    if (busy_) {
      ImGui::Spacing();
      ui::dot_text(col::kWarn, "%s", busy_text().c_str());
    }
    ImGui::Spacing();
    draw_source_details();
    ImGui::Spacing();
    // How the cameras run, the same rows as in the Rig's Cameras card (one setting, two places: D585).
    draw_rig_camera_modes();
    ImGui::Spacing();
    // Its cameras' model (PLUGINS-SPEC 8.14), made from the rig: typed in there.
    ImGui::PushTextWrapPos(0);
    ui::caption("Each camera's own settings (exposure, gain, ROI, lens and pose) and the lights are in the Rig.");
    ImGui::PopTextWrapPos();
    if (ui::icon_button("rig", Icon::None, "Open the rig", Tone::Neutral)) profile_view_ = Tab::Rig;
    ImGui::Spacing();
    ui::end_card();
  }

  void draw_source_details() {
    ImGui::BeginDisabled(busy_);
    switch (source_choice_) {
      case SourceKind::Any: {
        // Its settings are with it, below. A source that lists its devices (a camera's SDK): the
        // ones connected now, looked for only while stopped and when asked (it may take the
        // devices for a moment).
        const SourceEntry* ps = source_entry(stats_.source);
        if (ps == nullptr || !ps->lists) break;
        oi::Json found;
        {
          std::lock_guard lock(devices_mutex_);
          if (devices_source_ == ps->id) found = devices_found_;
        }
        if (devices_listing_) {
          ui::caption("Looking for %s…", ps->title.c_str());
        } else if (found.is_null()) {
          ui::caption("Connected: not looked for yet.");
        } else if (found.empty()) {
          ui::dot_text(col::kWarn, "None found. Check the cable (docs/hardware.md).");
        } else {
          for (const auto& d : found) {
            const std::string detail = d.value("detail", "");
            ui::dot_text(col::kGood, "%s%s%s", d.value("title", "").c_str(), detail.empty() ? "" : " · ", detail.c_str());
          }
        }
        if (ui::icon_button("listdev", Icon::None, "Look for devices", Tone::Ghost, idle())) list_devices(ps->id);
        if (ImGui::IsItemHovered()) ui::tooltip("Lists the ones connected now (only while stopped).");
        break;
      }
      case SourceKind::Video: {
        // One video per camera of the setup, in camera order, each standing in for its camera.
        const auto views = camera_views_now();
        size_video_paths(views.size());
        std::vector<std::string> files;
        for (std::size_t c = 0; c < video_paths_.size(); ++c) {
          ImGui::PushID(static_cast<int>(c));
          const std::string& sees = views[c];
          ImGui::Text("Camera %d", static_cast<int>(c));
          ImGui::SameLine(0, 8);
          ui::caption("%s", sees.empty() || sees == "nothing" ? "sees nothing" : ("sees the " + sees).c_str());
          ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browse_width());
          ImGui::InputTextWithHint("##path", "path to its video", video_paths_[c].data(), video_paths_[c].size());
          browse_into("browse", false, video_paths_[c].data(), video_paths_[c].size(), kVideoTypes);
          if (video_paths_[c][0]) files.emplace_back(video_paths_[c].data());
          ImGui::PopID();
        }
        const bool complete = !files.empty() && files.size() == video_paths_.size();
        if (!complete) ui::caption("One video for each camera.");
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ui::icon_button("usevid", Icon::Play, "Open", Tone::Primary, complete, 0, w)) {
          if (run("playback.videos", {{"files", files}})) notify("Videos in place of the cameras. Press Start.");
        }
        if (ImGui::IsItemHovered()) {
          ui::tooltip("Play the videos as the cameras, in a loop, with this profile. You can pause and scroll; while "
                      "paused, a changed setting shows on the frame at once.");
        }
        ImGui::SameLine();
        if (ui::icon_button("procvid", Icon::StepForward, "Reprocess", Tone::Neutral, complete, 0, w)) {
          ask_reprocess({{"files", files}, {"name", "reprocessed"}}, "the videos", false);
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Track every frame once, from start to end, as fast as possible, into a new session.");
        break;
      }
      case SourceKind::Recording: {
        ImGui::TextUnformatted("Session folder");
        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - browse_width());
        ImGui::InputTextWithHint("##folder", "path to a recording folder", recording_folder_, sizeof recording_folder_);
        browse_into("browse", true, recording_folder_, sizeof recording_folder_);
        ui::caption("The last recording is filled in for you. Another program's recording a plugin reads (OMLab Mobile's "
                    "folder) opens here too.");
        ImGui::Checkbox("With its own steps and settings", &as_recorded_);
        if (ImGui::IsItemHovered()) {
          ui::tooltip("Process it as it was recorded (the profile \"As recorded\"). Off: with this profile's steps and "
                      "settings. Either way its cameras, eye regions, events and calibration come from the recording.");
        }
        const bool have = recording_folder_[0] != 0;
        const float w = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (ui::icon_button("userec", Icon::Play, "Open", Tone::Primary, have, 0, w)) {
          if (run("playback.open", {{"path", std::string(recording_folder_)}, {"as_recorded", as_recorded_}})) {
            notify("Recording open in place of the cameras. Press Start.");
          }
        }
        if (ImGui::IsItemHovered()) {
          ui::tooltip("Play the recording in place of the cameras. You can pause and scroll; while paused, a changed "
                      "setting shows on the frame at once.");
        }
        ImGui::SameLine();
        if (ui::icon_button("procrec", Icon::StepForward, "Reprocess", Tone::Neutral, have, 0, w)) {
          ask_reprocess({{"path", std::string(recording_folder_)}, {"as_recorded", as_recorded_}, {"name", "reprocessed"}},
                        "the recording in " + fs::path(recording_folder_).filename().string(), false);
        }
        if (ImGui::IsItemHovered()) {
          ui::tooltip("Track every frame once, from start to end, into a new session next to the others. The original "
                      "is never changed; the new one keeps its frame numbers, times and events.");
        }
        break;
      }
      case SourceKind::Webcam: {
        ui::caption("Which camera, and the image size, are its settings below. It opens when you press Start.");
        ui::caption("The operating system may ask for permission to use the camera.");
        break;
      }
    }
    ImGui::EndDisabled();
  }

  /// Lists the devices a source finds connected (source.devices), in the background: it may
  /// take them for a moment.
  void list_devices(const std::string& source) {
    const SourceEntry* entry = source_entry(source);
    if (entry == nullptr || !entry->lists || !idle() || devices_listing_) return;
    if (devices_thread_.joinable()) devices_thread_.join();
    devices_listing_ = true;
    devices_thread_ = std::thread([this, source] {
      oi::Json devices = oi::Json::array();
      try {
        devices = client_->call("source.devices", {{"type", source}}).value("devices", oi::Json::array());
      } catch (const std::exception&) {
      }
      std::lock_guard lock(devices_mutex_);
      devices_source_ = source;
      devices_found_ = devices;
      devices_listing_ = false;
    });
  }

  /// Tools (top bar): occasional procedures, each in its own window.
  /// The ☰ menu (UI-SPEC 7): settings and occasional tools, from every screen and tab.
  void draw_main_menu(float h, float w) {
    ImGui::SetCursorPosY((h - w) * 0.5f);
    if (ui::icon_button("menu", Icon::Menu, nullptr, show_settings_ ? Tone::Primary : Tone::Ghost, true, w) ||
        std::exchange(open_main_menu_, false)) {
      ImGui::OpenPopup("##mainmenu");
    }
    if (ImGui::IsItemHovered()) ui::tooltip("Settings and profiles, help and tools");
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + 6), ImGuiCond_Appearing, ImVec2(1, 0));
    // The theme's padding: the top bar it opens from has none, which the menu would take.
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 10));
    const bool menu_open = ImGui::BeginPopup("##mainmenu");
    ImGui::PopStyleVar();
    if (menu_open) {
      if (ImGui::MenuItem("Settings…", nullptr, show_settings_)) {
        if (show_settings_) {
          show_settings_ = false;
        } else {
          open_settings(static_cast<int>(Tab::Rig));  // Settings opens at Active profile, its Rig (UI-SPEC 13.1)
        }
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Profiles, the data pipeline, recording and system settings.");
      if (local() && ImGui::MenuItem("Open recordings folder")) open_recordings_folder();
      if (ImGui::IsItemHovered()) ui::tooltip("%s", recordings_folder().c_str());
      ImGui::Separator();
      if (ImGui::MenuItem("Log…", log_has_new_error() ? "error" : nullptr, show_log_)) show_log_ = true;
      if (ImGui::IsItemHovered()) ui::tooltip("What happened in this run: state changes, commands, settings, warnings and errors.");
      if (ImGui::MenuItem("Latency test…", nullptr, show_latency_)) show_latency_ = true;
      if (ImGui::IsItemHovered()) ui::tooltip("Closed-loop latency of the whole system (Anderson, Cooper & Otero-Millan, 2026).");
      ImGui::MenuItem("Camera calibration", "later", false, false);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("Intrinsics and illuminator geometry: comes with real cameras and the 3D eye model.");
      }
      ImGui::Separator();
      if (ImGui::MenuItem("Details", nullptr, show_details_)) show_details_ = !show_details_;
      if (ImGui::IsItemHovered()) ui::tooltip("Engine statistics, connections and the event log.");
      if (ImGui::MenuItem("About OpenIris 2…", nullptr, show_about_)) show_about_ = true;
      if (ImGui::IsItemHovered()) ui::tooltip("The version and the exact build, to copy into a bug report.");
      ImGui::EndPopup();
    }
  }

  // ---- Quitting with unsaved changes (UI-SPEC 7) ----

  /// Where a setting appears in the full list: a source's settings in a section titled as
  /// the source describes itself, the core's in theirs.
  [[nodiscard]] Section section_of(const std::string& path) const {
    for (const auto& ps : sources_) {
      const std::string prefix = oi::settings_address("source", ps.id);
      if (path.rfind(prefix, 0) == 0) return {prefix, ps.title, ps.summary, true, Tab::Acquiring};
    }
    for (const auto& s : core_sections()) {
      if (path.rfind(s.prefix, 0) == 0) return s;
    }
    return core_sections().back();
  }
  /// Its place in the list: the core's sections in order, a source's with the sources.
  [[nodiscard]] static int section_order(const Section& s) {
    const auto& core = core_sections();
    for (std::size_t i = 0; i < core.size(); ++i) {
      if (core[i].prefix == s.prefix) return static_cast<int>(i);
    }
    for (std::size_t i = 0; i < core.size(); ++i) {
      if (core[i].prefix == "source.") return static_cast<int>(i);
    }
    return static_cast<int>(core.size());
  }

  /// A change for people: "Webcam · Camera", "Glints (blob) · Threshold", "Data pipeline steps".
  std::string change_label(const std::string& what) {
    static const std::pair<const char*, const char*> kParts[] = {
        {"description", "The description"}, {"pipeline", "Data pipeline steps"}, {"source", "The source"},      {"analysis", "Steps on the samples"},
        {"calibration", "Calibrations"},      {"record", "What recordings keep"}, {"monitor", "Monitor panels"}};
    for (const auto& [key, label] : kParts) {
      if (what == key) return label;
    }
    // A step's own setting: named after its component, as the component describes itself.
    for (const auto& st : steps_in_use()) {
      const std::string own = step_prefix(st);
      if (what.rfind(own, 0) != 0) continue;
      const oi::Json* p = catalog_entry(st.component);
      return (p != nullptr ? p->value("name", st.id) : st.id) + " · " + humanize(what.substr(own.size()));
    }
    const Section sec = section_of(what);
    const std::string& prefix = sec.prefix;
    return sec.title + " · " + humanize(what.rfind(prefix, 0) == 0 ? what.substr(prefix.size()) : what);
  }

  /// Reprocess asks first (the PI, 2026-11-11): what it will do, then Reprocess or Cancel. `what`:
  /// the file, for people (empty: what's open). `from_bar`: the playback bar's, which comes back to
  /// the frame it was on.
  void ask_reprocess(oi::Json params, std::string what, bool from_bar) {
    reprocess_params_ = std::move(params);
    reprocess_what_ = std::move(what);
    reprocess_from_bar_ = from_bar;
    reprocess_at_ = stats_.position;
    reprocess_models_.clear();
    if (const auto list = client_->query("calibration.list"); list && list->contains("models")) {
      for (const auto& m : (*list)["models"]) reprocess_models_.push_back(output_name(m.value("id", "")));
    }
    reprocess_folder_.clear();
    if (const auto engine = client_->query("engine.describe"); engine && engine->contains("folders")) {
      reprocess_folder_ = engine->at("folders").value("recordings", std::string());
    }
    reprocess_ask_ = true;
  }

  void draw_reprocess_dialog() {
    if (reprocess_ask_) {
      reprocess_ask_ = false;
      ImGui::OpenPopup("Reprocess?");
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(560, 0));
    reprocess_dialog_open_ = ImGui::BeginPopupModal("Reprocess?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove);
    if (!reprocess_dialog_open_) return;
    std::string what = reprocess_what_;
    if (what.empty()) {
      what = stats_.playback == oi::kRecordingSource ? "the recording " + stats_.playback_name
             : stats_.playback == oi::kVideoSource  ? "the videos " + stats_.playback_name
                                            : "the " + stats_.playback_title + " " + stats_.playback_name;
    }
    ImGui::PushFont(ui::fonts().title);
    ImGui::PushTextWrapPos(0);
    ImGui::Text("Reprocess %s?", what.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    const bool as_recorded = reprocess_params_.value("as_recorded", false);
    const bool open_file = !reprocess_params_.contains("path") && !reprocess_params_.contains("files");
    const bool recording = open_file ? stats_.playback == oi::kRecordingSource : reprocess_params_.contains("path");
    ImGui::Bullet();
    if (open_file && stats_.frame_count > 0) {
      ImGui::Text("Every frame (%lld) tracked again, from the first to the last, as fast as this computer allows.",
                  static_cast<long long>(stats_.frame_count));
    } else {
      ImGui::TextUnformatted("Every frame tracked again, from the first to the last, as fast as this computer allows.");
    }
    ImGui::Bullet();
    if (as_recorded) {
      ImGui::TextUnformatted("With its own steps and settings, as recorded.");
    } else {
      ImGui::Text("With the steps of the profile \"%s\", and the settings as they are now.", current_profile().c_str());
    }
    ImGui::Bullet();
    std::string models;
    for (const auto& m : reprocess_models_) models += (models.empty() ? "" : ", ") + m;
    if (recording && !(open_file && stats_.playback_calibrated)) {
      ImGui::TextUnformatted(open_file ? "With the recording's own calibration, as it was recorded."
                                       : "An OpenIris recording: with its own calibration, as it was recorded; another "
                                         "program's (OMLab Mobile): with the calibration in effect now.");
    } else if (models.empty()) {
      ImGui::TextUnformatted("No calibration in effect: no calibrated gaze.");
    } else {
      ImGui::Text("With the calibration in effect now, for every frame: %s.", models.c_str());
    }
    ImGui::Bullet();
    ImGui::Text("Into a new session%s%s; the original isn't changed.", reprocess_folder_.empty() ? "" : " in ",
                reprocess_folder_.c_str());
    if (reprocess_from_bar_ || running()) {
      ImGui::Bullet();
      ImGui::TextUnformatted(reprocess_from_bar_ ? "Playback stops while it runs; then the file opens here again, paused where it is now."
                                                 : "Tracking stops while it runs.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::icon_button("reproc-go", Icon::StepForward, "Reprocess", Tone::Primary)) {
      if (run("processing.run", reprocess_params_)) {
        if (reprocess_from_bar_) resume_at_ = reprocess_at_;
        notify("Reprocessing every frame into a new session…");
      }
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::icon_button("reproc-cancel", Icon::None, "Cancel", Tone::Ghost) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  /// Settings closing with changes made while it was open (the PI, 2026-11-16: "the settings
  /// dialog should ask when closed if the settings have changed"): it stays open behind the same
  /// question quitting asks, Save or Keep unsaved. Changes made before it opened (the subject
  /// parameters in Eyes) don't ask by themselves; quitting does.
  void watch_settings_closing() {
    if (show_settings_ && !settings_was_open_) settings_changes_at_open_ = unsaved_changes();
    if (!show_settings_ && settings_was_open_ && !settings_close_confirmed_) {
      const auto now = unsaved_changes();
      if (!now.empty() && now != settings_changes_at_open_) {
        show_settings_ = true;  // kept open behind the question
        save_dialog_for_settings_ = true;
        quit_dialog_ = true;
      }
    }
    settings_close_confirmed_ = false;
    settings_was_open_ = show_settings_;
  }
  /// Settings closed after the question: no second one.
  void close_settings_confirmed() {
    show_settings_ = false;
    settings_close_confirmed_ = true;
  }

  void draw_quit_dialog() {
    if (quit_dialog_) {
      quit_dialog_ = false;
      quit_changes_ = unsaved_changes();
      const std::string current = current_profile();
      bool built_in = current.empty();
      for (const auto& p : profiles()) {
        if (p.name == current) built_in = p.built_in;
      }
      quit_built_in_ = built_in;
      // A built-in profile's changes go to a new one, named after it to start with.
      const std::string suggested = !built_in ? current : current.empty() ? "My profile" : current + ", mine";
      std::snprintf(profile_name_, sizeof profile_name_, "%s", suggested.c_str());
      ImGui::OpenPopup("Save changes?");
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(520, 0));
    if (!ImGui::BeginPopupModal("Save changes?", nullptr, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) return;
    const std::string current = current_profile();
    const bool for_settings = save_dialog_for_settings_;
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted(!for_settings ? "Save your changes before quitting?"
                           : quit_built_in_ ? "Save your changes as a new profile?"
                                            : "Save your changes to the profile?");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    if (current.empty()) {
      ImGui::TextUnformatted("These changes aren't in any profile yet:");
    } else {
      ImGui::Text("Changed since \"%s\" was %s:", current.c_str(), "loaded or saved");
    }
    const std::size_t shown = std::min<std::size_t>(quit_changes_.size(), 6);
    for (std::size_t i = 0; i < shown; ++i) {
      ImGui::Bullet();
      ImGui::TextUnformatted(change_label(quit_changes_[i]).c_str());
    }
    if (quit_changes_.size() > shown) ui::caption("and %d more", static_cast<int>(quit_changes_.size() - shown));
    ImGui::Spacing();
    if (quit_built_in_) {
      ui::caption(current.empty() ? "Save them as a profile to have them next time."
                                  : "\"%s\" is built in and can't be changed: save them as a new profile.",
                  current.c_str());
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "Profile name");
      ImGui::SameLine(0, 12);
      ImGui::SetNextItemWidth(-1);
      if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
      ImGui::InputText("##quitname", profile_name_, sizeof profile_name_);
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    const std::string save_label = quit_built_in_ ? "Save as new profile" : "Save \"" + current + "\"";
    if (ui::icon_button("quitsave", Icon::None, save_label.c_str(), Tone::Primary, !quit_built_in_ || profile_name_[0] != 0)) {
      const std::string name = quit_built_in_ ? std::string(profile_name_) : current;
      if (run("profile.save", {{"name", name}})) {
        if (for_settings) {
          notify("Profile saved: " + name);
          close_settings_confirmed();
        } else {
          quit_confirmed_ = true;
        }
        save_dialog_for_settings_ = false;
        ImGui::CloseCurrentPopup();
      }
    }
    ImGui::SameLine();
    if (ui::icon_button("quitdiscard", Icon::None, for_settings ? "Keep unsaved" : "Quit without saving", Tone::Neutral)) {
      if (for_settings) {
        close_settings_confirmed();  // the changes stay in use; quitting asks again
      } else {
        quit_confirmed_ = true;
      }
      save_dialog_for_settings_ = false;
      ImGui::CloseCurrentPopup();
    }
    if (for_settings && ImGui::IsItemHovered()) {
      ui::tooltip("Close Settings: the changes stay in use, not in the profile, and quitting asks again.");
    }
    ImGui::SameLine();
    if (ui::icon_button("quitcancel", Icon::None, "Cancel", Tone::Ghost) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
      save_dialog_for_settings_ = false;  // back to Settings, still open
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  // ---- Log (UI-SPEC 7) ----
  // This run's log (spec 19.1): what the file in the logs folder holds, newest at the bottom.

  /// Reads the recent log lines, at most a few times a second (4 Hz while the window is open,
  /// once a second otherwise, for the status bar's error badge).
  void poll_log() {
    const double t = oi::now();
    if (t - log_polled_ < (show_log_ ? 0.25 : 1.0)) return;
    log_polled_ = t;
    if (!local()) {
      // The engine's log, read through the engine (log.recent); this app's own stays in its file.
      client_->run("log.recent", {{"lines", 1000}}, [this](const oi::Client::Reply& r) {
        if (r.ok) set_log_lines(r.result.value("lines", std::vector<std::string>{}));
      });
      return;
    }
    set_log_lines(oi::recent_log_lines(1000));
  }

  void set_log_lines(std::vector<std::string> lines) {
    log_lines_ = std::move(lines);
    // The newest error line: the badge shows until the window has been opened since it appeared.
    for (auto it = log_lines_.rbegin(); it != log_lines_.rend(); ++it) {
      if (log_level_of(*it) == 2) {
        log_newest_error_ = *it;
        break;
      }
    }
    if (show_log_) log_seen_error_ = log_newest_error_;
  }

  /// 0 info or debug, 1 warning, 2 error (a crash report counts as an error).
  static int log_level_of(const std::string& line) {
    if (line.find("  ERROR  ") != std::string::npos || line.rfind("*** CRASH", 0) == 0) return 2;
    if (line.find("  WARNING  ") != std::string::npos) return 1;
    return 0;
  }

  [[nodiscard]] bool log_has_new_error() const { return !log_newest_error_.empty() && log_newest_error_ != log_seen_error_; }

  /// Whether a path in a field is one on this computer: the engine runs in this app. A dialog to
  /// choose one is offered only then (an engine elsewhere opens paths on its own computer).
  [[nodiscard]] bool paths_here() const { return kHaveFileDialog && local(); }

  /// The width a browse button takes beside a field, with its gap (0 when there is none).
  [[nodiscard]] float browse_width() const { return paths_here() ? ImGui::GetFrameHeight() + 4.0f : 0.0f; }

  /// A folder button after the last item, on its line, that opens the system's dialog to choose a
  /// folder or a file (UI-SPEC 9), or where to save one (`save`). Returns the chosen path; empty if
  /// cancelled or not offered.
  std::string browse_button(const char* id, bool folder, const std::string& current,
                            const std::vector<std::string>& types = {}, bool enabled = true, bool save = false) {
    if (!paths_here()) return {};
    ImGui::SameLine(0, 4);
    const bool pressed = ui::icon_button(id, Icon::Folder, nullptr, Tone::Neutral, enabled);
    if (ImGui::IsItemHovered()) ui::tooltip(folder ? "Choose a folder." : save ? "Choose where to save it." : "Choose a file.");
    return pressed ? choose_path(folder, current, types, save) : std::string();
  }

  /// The same, for a field kept in a character buffer: the chosen path goes into it.
  void browse_into(const char* id, bool folder, char* buf, std::size_t size, const std::vector<std::string>& types = {}) {
    const std::string chosen = browse_button(id, folder, buf, types);
    if (!chosen.empty()) std::snprintf(buf, size, "%s", chosen.c_str());
  }

  /// Opens a folder in Finder or Explorer (or the file manager on Linux), without waiting.
  static void open_in_file_manager(const fs::path& folder) {
    if (folder.empty()) return;
#if defined(__APPLE__)
    const std::string cmd = "open \"" + folder.string() + "\"";
#elif defined(_WIN32)
    const std::string cmd = "explorer \"" + folder.string() + "\"";
#else
    const std::string cmd = "xdg-open \"" + folder.string() + "\"";
#endif
    std::thread([cmd] { [[maybe_unused]] const int r = std::system(cmd.c_str()); }).detach();
  }

  /// Shows a file in Finder or Explorer (or opens its folder on Linux), without waiting.
  static void reveal_in_file_manager(const fs::path& file) {
    if (file.empty()) return;
#if defined(__APPLE__)
    const std::string cmd = "open -R \"" + file.string() + "\"";
#elif defined(_WIN32)
    const std::string cmd = "explorer /select,\"" + file.string() + "\"";
#else
    const std::string cmd = "xdg-open \"" + file.parent_path().string() + "\"";
#endif
    std::thread([cmd] { [[maybe_unused]] const int r = std::system(cmd.c_str()); }).detach();
  }

  void draw_log_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(820, 420), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + 40, vp->WorkPos.y + vp->WorkSize.y - 460), ImGuiCond_FirstUseEver);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("Log", &show_log_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
      // Tools: filter, warnings and errors only, copy, the folder.
      ImGui::SetNextItemWidth(220);
      ImGui::InputTextWithHint("##filter", "Filter", log_filter_, sizeof log_filter_);
      ImGui::SameLine(0, 12);
      ImGui::Checkbox("Warnings and errors only", &log_problems_only_);
      const std::string filter = log_filter_;
      auto lower = [](std::string s) {
        for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return s;
      };
      const std::string needle = lower(filter);
      std::vector<const std::string*> shown;
      for (const auto& l : log_lines_) {
        if (log_problems_only_ && log_level_of(l) == 0) continue;
        if (!needle.empty() && lower(l).find(needle) == std::string::npos) continue;
        shown.push_back(&l);
      }
      ImGui::SameLine(0, 12);
      if (ui::icon_button("copy", Icon::None, "Copy all", Tone::Neutral)) {
        std::string all;
        for (const auto* l : shown) all += *l + "\n";
        ImGui::SetClipboardText(all.c_str());
        notify(std::to_string(shown.size()) + " log lines copied.");
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Copies the lines shown (with the filter applied).");
      ImGui::SameLine(0, 8);
      const fs::path path = local() ? oi::log_path() : fs::path();  // the engine's is on its computer
      if (ui::icon_button("folder", Icon::Folder, "Open log folder", Tone::Neutral, !path.empty())) reveal_in_file_manager(path);
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("%s", path.empty() ? "No log file in this run." : "Shows this run's log file. One file per run; the last 30 are kept.");
      }
      ui::caption("%s · %zu of %zu lines%s", path.empty() ? "not written to a file" : path.string().c_str(), shown.size(),
                  log_lines_.size(), log_lines_.size() >= 1000 ? " (the last 1000; the file has them all)" : "");

      // The lines, newest at the bottom; it follows new lines while scrolled to the end.
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kBackground);
      ImGui::BeginChild("##lines", ImVec2(0, 0), ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
      ImGui::PushFont(ui::fonts().mono);
      const bool at_end = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4;
      ImGuiListClipper clip;
      clip.Begin(static_cast<int>(shown.size()));
      while (clip.Step()) {
        for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
          const std::string& l = *shown[static_cast<std::size_t>(i)];
          const int level = log_level_of(l);
          ImGui::PushStyleColor(ImGuiCol_Text, col::vec(level == 2 ? col::kBad : level == 1 ? col::kWarn : col::kTextDim));
          ImGui::TextUnformatted(l.c_str());
          ImGui::PopStyleColor();
        }
      }
      if (shown.empty()) ui::caption("%s", log_lines_.empty() ? "Nothing logged yet." : "No lines match.");
      if (at_end && shown.size() != log_shown_count_) ImGui::SetScrollHereY(1.0f);
      log_shown_count_ = shown.size();
      ImGui::PopFont();
      ImGui::EndChild();
      ImGui::PopStyleColor();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }

  void draw_latency_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(440, 0), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + 120), ImGuiCond_FirstUseEver,
                            ImVec2(0.5f, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("Latency test", &show_latency_,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_AlwaysAutoResize)) {
      draw_latency_body();
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }

  void draw_latency_body() {
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 400);
    ui::caption("Closed-loop latency after Anderson, Cooper & Otero-Millan (2026). For now on a simulated camera "
                "and display, whose true latency is known.");
    ImGui::Spacing();
    if (ImGui::BeginTable("lat", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(400, 0))) {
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
    const bool running_test = latency_running_.load();
    if (ui::icon_button("runlat", Icon::Play, running_test ? "Running…" : "Run test (6 s)", Tone::Primary,
                        !running_test && !busy_ && idle() && tracker_ != nullptr, 0, 400)) {
      start_latency_test();
    }
    if (!idle() && !running_test) ui::caption("Stop tracking first: the test runs its own simulated loop.");
    if (!tracker_) ui::caption("Connected to another engine: the test runs only with the engine in this app.");
    std::lock_guard lock(latency_mutex_);
    if (latency_view_.done) {
      ImGui::Spacing();
      if (!latency_view_.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, col::kBad);
        ImGui::TextWrapped("%s", latency_view_.error.c_str());
        ImGui::PopStyleColor();
      } else if (ImGui::BeginTable("latres", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg, ImVec2(400, 0))) {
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
    ImGui::PopTextWrapPos();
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
        if (!tracker_) throw std::runtime_error("it runs only with the engine in this app");
        view.r = oi::run_latency_simulation(*tracker_, sim, 6.0, &view.truth);
      } catch (const std::exception& e) {
        view.error = std::string("Latency test failed: ") + e.what();
      }
      view.done = true;
      std::lock_guard lock(latency_mutex_);
      latency_view_ = view;
      latency_running_ = false;
    });
  }

  // ---- The full settings list (Setup, and Show all settings in Eyes) ----

  /// Whether a setting belongs to something in use. Settings stay declared after their source or
  /// stage is replaced (they keep their values), but the interface shows only those in use: the
  /// current source's cameras and settings, the stages in the pipeline, the analysis steps that
  /// run.
  bool in_use(const std::string& path) {
    auto starts = [&](const std::string& p) { return path.rfind(p, 0) == 0; };
    const int n_cameras = static_cast<int>(cameras().size());
    auto camera_ok = [&](const std::string& rest) {
      // "camera<N>." or "<N>.": the camera must exist.
      std::size_t i = rest.rfind("camera", 0) == 0 ? 6 : 0;
      std::size_t j = i;
      while (j < rest.size() && std::isdigit(static_cast<unsigned char>(rest[j]))) ++j;
      if (j == i || j >= rest.size() || rest[j] != '.') return true;
      return std::stoi(rest.substr(i, j - i)) < n_cameras;
    };
    if (starts("rig.camera")) return camera_ok(path.substr(4));  // only the source's cameras' rig numbers
    if (oi::is_light_rig_path(path)) {  // only the rig's lights'
      const oi::Value* n = client_->settings()->value(oi::kRigLights);
      return n && std::atoi(path.c_str() + 9) <= static_cast<int>(as_number(*n));
    }
    if (starts("eyes.")) {
      // Each eye's region, set by hand: only when no step in use finds the regions every frame
      // (a face stage's replace them: an output of kind region).
      for (const auto& st : steps_in("frameset")) {
        const oi::Json* e = catalog_entry(st.component);
        if (!e) continue;
        for (const auto& o : (*e)["outputs"]) {
          if (output_kind(o.value("id", "")) == "region") return false;
        }
      }
      return true;
    }
    if (starts("source.")) {
      const std::string own = source_prefix();
      if (!starts(own)) return false;
      return camera_ok(path.substr(own.size()));
    }
    // A step in use has it: its own (named after the step), or one its component shares (the pupil
    // threshold) (PLUGINS-SPEC 18.7).
    if (starts("pipeline.")) return any_step_has_setting("frameset", path) || any_step_has_setting("eye", path);
    if (starts("calibration.")) return any_step_has_setting("calibration", path);
    if (starts("analysis.")) return any_step_has_setting("analysis", path);
    return true;
  }

  /// The settings of one tab, or of all of them (no tab).
  void draw_settings_list(std::optional<Tab> tab = std::nullopt, std::optional<Tab> also = std::nullopt) {
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##filter", "Search settings…", settings_filter_, sizeof settings_filter_);
    ImGui::Spacing();
    const auto descs = client_->settings()->descriptors();
    const auto snap = client_->settings()->snapshot();
    std::string filter = settings_filter_;
    for (char& c : filter) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    std::map<std::pair<int, std::string>, std::vector<int>> by_section;  // (order, prefix) → settings
    std::map<std::string, Section> sections;
    for (int i = 0; i < static_cast<int>(descs.size()); ++i) {
      const auto& d = descs[static_cast<std::size_t>(i)];
      if (d.internal) continue;  // its interface changes it
      if (!filter.empty()) {
        std::string hay = d.path + " " + d.label + " " + d.help;
        for (char& c : hay) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (hay.find(filter) == std::string::npos) continue;
      }
      const Section s = section_of(d.path);
      if (tab && s.tab != *tab && !(also && s.tab == *also)) continue;
      if (!in_use(d.path)) continue;
      by_section[{section_order(s), s.prefix}].push_back(i);
      sections.emplace(s.prefix, s);
    }
    if (by_section.empty()) ui::caption("No setting matches \"%s\".", settings_filter_);
    // Two columns when the window is wide enough (the PI, 2026-11-14): whole sections in each, the
    // first as long as the second, or nearly.
    std::vector<std::pair<const std::pair<int, std::string>*, const std::vector<int>*>> list;
    for (const auto& [key, items] : by_section) list.emplace_back(&key, &items);
    std::size_t split = list.size();
    if (ImGui::GetContentRegionAvail().x >= 1000.0f && list.size() > 1) {
      int total = 0;
      for (const auto& e : list) total += static_cast<int>(e.second->size()) + 3;
      int left = 0, best = total;
      for (std::size_t k = 1; k < list.size(); ++k) {
        left += static_cast<int>(list[k - 1].second->size()) + 3;
        if (std::max(left, total - left) < best) {
          best = std::max(left, total - left);
          split = k;
        }
      }
    }
    const bool columns = split < list.size() &&
                         ImGui::BeginTable("##syscols", 2, ImGuiTableFlags_SizingStretchSame | ImGuiTableFlags_PadOuterX);
    if (columns) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
    }
    for (std::size_t k = 0; k < list.size(); ++k) {
      if (columns && k == split) ImGui::TableSetColumnIndex(1);
      const auto& key = *list[k].first;
      const auto& items = *list[k].second;
      const Section& s = sections.at(key.second);
      // A component's section says which steps it belongs to.
      std::string title = s.title;
      if (s.component) {
        const std::string prefix = s.prefix;
        std::string whose;
        if (prefix.rfind("pipeline.", 0) == 0) {
          // The steps in use whose settings are in this section.
          for (const auto& st : steps_in_use()) {
            if (st.list != "frameset" && st.list != "eye") continue;
            const std::string own = step_prefix(st);
            if (own.rfind(prefix, 0) == 0 || prefix.rfind(own, 0) == 0) whose += (whose.empty() ? "" : ", ") + st.id;
          }
        } else if (prefix.rfind("analysis.", 0) == 0 || prefix.rfind("calibration.", 0) == 0) {
          // Named after the component: analysis.events.saccades.velocity., calibration.gaze.eye_model.
          whose = prefix.substr(prefix.find('.') + 1, prefix.size() - prefix.find('.') - 2);
        } else if (prefix.rfind("source.", 0) == 0 && prefix.size() > 7) {
          whose = "source." + prefix.substr(7, prefix.size() - 8);
        }
        if (!whose.empty()) title += "  ·  " + whose;
      }
      // Always open (the PI, 2026-11-14): a group's header, not a section to open.
      ui::group_header(title.c_str(), k == 0 || (columns && k == split));
      if (!s.description.empty()) {
        ImGui::PushTextWrapPos(0);
        ui::caption("%s", s.description.c_str());
        ImGui::PopTextWrapPos();
      }
      ImGui::PushID(s.prefix.c_str());
      if (ImGui::BeginTable("##rows", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        for (int i : items) {
          if (i >= snap->size()) continue;
          const auto& d = descs[static_cast<std::size_t>(i)];
          std::string label = d.path.substr(s.prefix.size());
          if (label.empty()) label = d.path;
          draw_setting_row(d, snap->value(i), humanize(label));
        }
        ImGui::EndTable();
      }
      if (s.prefix == "recording.") draw_recordings_folder();
      ImGui::PopID();
      ImGui::Spacing();
    }
    if (columns) ImGui::EndTable();
  }

  /// One setting as a table row: label, control. Returns true while the control is hovered or in
  /// use (for the Eyes view's preview).
  /// `after`: drawn by the control right after its + (the Eyes view's pin).
  bool draw_setting_row(const oi::ParamDesc& d, const oi::Value& v, const std::string& label,
                        const std::function<void()>& after = nullptr) {
    // A group's parts are one row (UI-SPEC 13.3), drawn where its first part is met.
    if (d.group) {
      if (!first_meeting(*d.group)) return false;
      control_pin_ = after;
      const bool engaged = draw_group_row(*d.group);
      control_pin_ = nullptr;
      return engaged;
    }
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    const bool locked = setting_locked(d);
    // "Changed" compares with what reset goes back to: the profile's value, or the default.
    const oi::Value reset = reset_value(d);
    const bool modified = !(v == reset);
    ImGui::AlignTextToFramePadding();
    if (modified) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x - 7, p.y + ImGui::GetFrameHeight() * 0.5f), 2.5f, col::kAccent);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, locked ? col::kTextFaint : col::kTextDim);
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) setting_tooltip(d, modified, reset);
    if (d.live == oi::Live::Idle && d.path.rfind("remote.", 0) == 0) {
      // Remote control is read when the app starts: a change waits for the next launch.
      ImGui::SameLine(0, 8);
      ImGui::PushFont(ui::fonts().small);
      ImGui::TextColored(col::vec(col::kTextFaint), "after restart");
      ImGui::PopFont();
      if (ImGui::IsItemHovered()) ui::tooltip("Read when OpenIris 2 starts: quit and open it again to apply.");
    }
    ImGui::TableNextColumn();
    control_pin_ = after;
    const bool engaged = draw_setting_control(d, v, locked, modified, reset);
    control_pin_ = nullptr;
    return engaged;
  }

  /// The pin beside a subject parameter that has a preview: a box that keeps the preview on the eye
  /// images all the time, not only while the setting is adjusted (saved with the profile).
  void draw_pin(const std::string& base, const oi::ParamDesc& d) {
    if (d.preview.empty()) return;
    bool on = preview_pinned(base);
    ImGui::PushID(("pin" + base).c_str());
    // Small and close to the +, centered on the row: it's rarely wanted.
    const float row_h = ImGui::GetFrameHeight();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(2, 2));
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (row_h - ImGui::GetFrameHeight()) * 0.5f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, col::kField);
    if (ImGui::Checkbox("##pin", &on)) set_overlay_choice("pinned", base, on);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::PopID();
    if (ImGui::IsItemHovered()) ui::tooltip("Show on the image all the time, not only while adjusting.");
  }

  [[nodiscard]] oi::Value reset_value(const oi::ParamDesc& d) const { return client_->settings()->reset_value(d.path); }

  // ---- Groups (UI-SPEC 13.3): settings that are one thing, one row ----

  /// The first time this frame, in this place, that a group is met: its other parts draw nothing.
  bool first_meeting(const oi::GroupDesc& g) {
    if (groups_frame_ != ImGui::GetFrameCount()) {
      groups_frame_ = ImGui::GetFrameCount();
      groups_drawn_.clear();
    }
    return groups_drawn_.insert(ImGui::GetID(g.path.c_str())).second;
  }
  /// A part of a group other than its first: its row is the group's, drawn with the first.
  static bool later_part(const oi::ParamDesc& d) { return d.group && d.group->parts.front().second != d.path; }
  /// The label a setting's row has: its group's, or its own.
  static std::string row_label(const oi::ParamDesc& d, const std::string& own) {
    return d.group && !d.group->label.empty() ? d.group->label : own;
  }
  /// The parts' places in the settings; empty if one isn't declared.
  std::vector<int> group_parts(const oi::GroupDesc& g) {
    std::vector<int> out;
    const auto view = client_->settings();
    for (const auto& [part, path] : g.parts) {
      const int i = view->index_of(path);
      if (i < 0 || i >= view->snapshot()->size()) return {};
      out.push_back(i);
    }
    return out;
  }
  /// The sensor a rectangle or size lies on: its camera's, or the camera that sees its eye.
  oi::Rect group_sensor(const oi::GroupDesc& g) {
    int camera = g.camera;
    if (g.eye_camera >= 0) camera = eye_mapping()[static_cast<std::size_t>(g.eye_camera)].camera;
    const auto cams = cameras();
    if (camera < 0 || camera >= static_cast<int>(cams.size())) return {};
    return {0, 0, cams[static_cast<std::size_t>(camera)].width, cams[static_cast<std::size_t>(camera)].height};
  }
  /// What Set gives a group showing its named value ("Automatic"): the region in use, to change.
  std::optional<std::vector<oi::Value>> group_start(const oi::GroupDesc& g) {
    if (g.kind != oi::GroupKind::Rectangle) return std::nullopt;
    oi::Rect r;
    if (g.eye_camera >= 0) {
      const oi::EyeRegion m = eye_mapping()[static_cast<std::size_t>(g.eye_camera)];
      if (m.camera < 0) return std::nullopt;
      r = m.region;
      if (r.width <= 0 || r.height <= 0) r = group_sensor(g);  // all of the camera's image
      if (r.width <= 0) return std::nullopt;
    } else {
      r = group_sensor(g);
      if (r.width <= 0) return std::nullopt;
    }
    return std::vector<oi::Value>{std::int64_t{r.x}, std::int64_t{r.y}, std::int64_t{r.width}, std::int64_t{r.height}};
  }
  /// Changes a group's parts as one change.
  void set_group(const oi::GroupDesc& g, const std::vector<oi::Value>& values) {
    const std::vector<oi::Value>& next = values;
    if (g.kind == oi::GroupKind::Angles) aim_custom_.insert(g.path);  // typed angles are the person's, even where they match an eye
    std::vector<std::pair<std::string, oi::Value>> list;
    for (std::size_t k = 0; k < g.parts.size() && k < next.size(); ++k) list.emplace_back(g.parts[k].second, next[k]);
    if (g.kind == oi::GroupKind::Place && !g.aim.empty() && aim_custom_.count(g.aim) == 0) reaim_moved_place(g, next, list);
    client_->set_together(list, [this](const oi::Client::Reply& r) {
      if (!r.ok) notify(r.error, true);
    });
  }
  /// What is placed that points at an eye (its yaw and pitch are what the Aim control gives from where it is: a camera, a light) keeps pointing at it when its
  /// place is edited (UI-SPEC 13.3): `next`, a Place group's three values as asked for, adds to `list` the angles aimed again from there. A thing that points
  /// elsewhere (or Custom was picked) keeps its angles. Only an edit here does it: a calibration that moves a camera is the engine's.
  void reaim_moved_place(const oi::GroupDesc& g, const std::vector<oi::Value>& next, std::vector<std::pair<std::string, oi::Value>>& list) {
    const oi::GroupDesc* angles = group_at(g.aim);
    if (!angles || g.parts.size() != 3 || next.size() != 3 || angles->parts.size() < 2) return;
    const auto snap = client_->settings()->snapshot();
    std::array<double, 3> was{}, now{};
    for (std::size_t k = 0; k < 3; ++k) {
      const int i = snap->index_of(g.parts[k].second);
      if (i < 0) return;
      was[k] = as_number(snap->value(i));
      now[k] = as_number(next[k]);
    }
    if (now == was) return;
    const int iy = snap->index_of(angles->parts[0].second), ip = snap->index_of(angles->parts[1].second);
    if (iy < 0 || ip < 0) return;
    const std::optional<oi::AimAt> pointed = oi::aim_target_of({was[0], was[1], was[2]}, as_number(snap->value(iy)), as_number(snap->value(ip)));
    if (!pointed) return;
    const oi::AimAngles a = oi::aim_angles({now[0], now[1], now[2]}, oi::aim_place(*pointed));
    list.emplace_back(angles->parts[0].second, a.yaw);
    list.emplace_back(angles->parts[1].second, a.pitch);
  }
  static std::string units_shown(const std::string& units) { return units == "deg" ? "\xC2\xB0" : units; }

  void group_tooltip(const oi::GroupDesc& g, const std::string& lock) {
    std::string text = g.help.empty() ? g.label : g.help;
    text += "\nDrag a number sideways, or double-click it to type. Right-click a number to reset only it.";
    if (g.kind == oi::GroupKind::Range) text = (g.help.empty() ? g.label : g.help) + "\nDrag a handle; \xE2\x88\x92 and + move the one last used (Shift: ten steps).";
    if (!lock.empty()) text += "\n" + lock;
    for (const auto& [part, path] : g.parts) text += "\n" + part + ": " + path;
    ui::tooltip("%s", text.c_str());
  }

  bool draw_group_row(const oi::GroupDesc& g) {
    const std::vector<int> idx = group_parts(g);
    if (idx.empty()) return false;
    const auto view = client_->settings();
    const auto& descs = view->descriptors();
    std::string lock;
    bool modified = false;
    for (int i : idx) {
      const auto& d = descs[static_cast<std::size_t>(i)];
      if (lock.empty()) lock = lock_note(d);
      modified = modified || !(view->snapshot()->value(i) == reset_value(d));
    }
    const bool locked = !lock.empty();
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    if (modified) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(p.x - 7, p.y + ImGui::GetFrameHeight() * 0.5f), 2.5f, col::kAccent);
    }
    ImGui::PushStyleColor(ImGuiCol_Text, locked ? col::kTextFaint : col::kTextDim);
    std::string label = g.label.empty() ? humanize(g.path.substr(g.path.rfind('.') + 1)) : g.label;
    if (g.kind == oi::GroupKind::Place || g.kind == oi::GroupKind::Angles) {
      // What the boxes are, once, in the label: "Place (x y z, mm)", "Angles (yaw pitch roll, deg)" (the boxes have bare numbers).
      std::string parts;
      for (const auto& part : g.parts) parts += (parts.empty() ? "" : " ") + part.first;
      label += " (" + parts + (descs[static_cast<std::size_t>(idx.front())].units.empty() ? "" : ", " + descs[static_cast<std::size_t>(idx.front())].units) + ")";
    }
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) group_tooltip(g, lock);
    ImGui::TableNextColumn();
    const bool engaged = draw_group_control(g);
    if (g.kind == oi::GroupKind::Angles) {
      if (const oi::GroupDesc* place = place_of(g)) draw_aim_row(g, *place);
    }
    return engaged;
  }

  /// A group's control (UI-SPEC 13.3): a range is a slider with two handles and − and +; the other
  /// kinds a number box per part, in a line ("x 120  y 80   400 × 300 px"); a named value of the
  /// whole is words, with Set. Then one reset for all its parts.
  bool draw_group_control(const oi::GroupDesc& g) {
    const std::vector<int> idx = group_parts(g);
    if (idx.empty()) return false;
    const auto view = client_->settings();
    const auto& descs = view->descriptors();
    const auto snap = view->snapshot();
    std::vector<oi::Value> vals;
    std::string lock;
    bool modified = false;
    for (int i : idx) {
      const auto& d = descs[static_cast<std::size_t>(i)];
      vals.push_back(snap->value(i));
      if (lock.empty()) lock = lock_note(d);
      modified = modified || !(snap->value(i) == reset_value(d));
    }
    const bool locked = !lock.empty();
    ImGui::PushID(g.path.c_str());
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float avail = ImGui::GetContentRegionAvail().x - ui::reset_button_width();
    std::vector<oi::Value> next = vals;
    bool changed = false;
    bool engaged = false;
    ImGui::BeginDisabled(locked);
    const std::string* whole = nullptr;
    for (const auto& n : g.named) {
      bool all = true;
      for (const auto& v : vals) all = all && same_number(v, n.value);
      if (all) whole = &n.words;
    }
    if (whole) {
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(whole->c_str());
      engaged = ImGui::IsItemHovered();
      if (ImGui::IsItemHovered()) group_tooltip(g, lock);
      if (const auto start = group_start(g)) {
        ImGui::SameLine(0, 10);
        if (ui::icon_button("set", Icon::None, "Set", Tone::Neutral)) {
          next = *start;
          changed = true;
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Start from what's in use now, to change it.");
      }
    } else if (g.kind == oi::GroupKind::Range && idx.size() == 2) {
      engaged = draw_range_control(g, idx, next, changed, avail);
    } else {
      engaged = draw_number_fields(g, idx, next, changed, avail);
    }
    ImGui::EndDisabled();
    if (changed) set_group(g, next);
    // A size asked of a camera that gave another: say so.
    if (g.kind == oi::GroupKind::Size && g.camera >= 0 && !idle()) {
      const oi::Rect got = group_sensor(g);
      if (got.width > 0 && (got.width != static_cast<int>(as_number(vals[0])) || got.height != static_cast<int>(as_number(vals[1])))) {
        ImGui::SameLine(0, 8);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(col::vec(col::kTextDim), "got %d \xC3\x97 %d", got.width, got.height);
        if (ImGui::IsItemHovered()) ui::tooltip("The camera gave the size it has nearest to the one asked for.");
      }
    }
    // The reset, at the end of the row.
    std::string help = "Reset to";
    for (std::size_t k = 0; k < idx.size(); ++k) help += (k ? ", " : " ") + shown_text(descs[static_cast<std::size_t>(idx[k])], reset_value(descs[static_cast<std::size_t>(idx[k])]));
    if (ui::reset_button("##reset", modified && !locked, help.c_str(), ui::reset_spacing(right))) reset_setting(g.path);
    ImGui::PopID();
    return engaged;
  }

  /// A group's parts as number boxes in a line: dragged sideways, double-clicked to type.
  bool draw_number_fields(const oi::GroupDesc& g, const std::vector<int>& idx, std::vector<oi::Value>& next, bool& changed,
                          float avail) {
    const auto view = client_->settings();
    const auto& descs = view->descriptors();
    const auto kind = g.kind;
    const bool flat = kind == oi::GroupKind::Rectangle || kind == oi::GroupKind::Size || kind == oi::GroupKind::Point;
    // What goes before each box, and after the last.
    std::vector<std::string> before(idx.size());
    for (std::size_t k = 0; k < idx.size(); ++k) {
      const std::string& part = g.parts[k].first;
      if (kind == oi::GroupKind::Rectangle) before[k] = k == 0 ? "x" : k == 1 ? "y" : k == 3 ? "\xC3\x97" : "";
      else if (kind == oi::GroupKind::Size) before[k] = k == 1 ? "\xC3\x97" : "";
      else if (kind == oi::GroupKind::Point) before[k] = part;
      else before[k] = "";  // a place's and angles' are named in the row's label
    }
    const std::string after = flat ? units_shown(descs[static_cast<std::size_t>(idx[0])].units) : std::string();
    float texts = 0;
    const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
    for (std::size_t k = 0; k < idx.size(); ++k) {
      if (!before[k].empty()) texts += ImGui::CalcTextSize(before[k].c_str()).x + gap;
      texts += k == 2 && kind == oi::GroupKind::Rectangle ? 10 : gap;
    }
    if (!after.empty()) texts += ImGui::CalcTextSize(after.c_str()).x + gap;
    // Too narrow for the part names (a card at the side): the boxes alone, each with its units; the
    // names are in the tooltip. The row keeps its reset in view.
    if (!flat && (avail - texts) / static_cast<float>(idx.size()) < 56.0f) {
      for (auto& b : before) b.clear();
      texts = gap * static_cast<float>(idx.size());
    }
    const float box = std::max(36.0f, (avail - texts) / static_cast<float>(idx.size()));
    const oi::Rect sensor = kind == oi::GroupKind::Rectangle ? group_sensor(g) : oi::Rect{};
    bool engaged = false;
    for (std::size_t k = 0; k < idx.size(); ++k) {
      const auto& d = descs[static_cast<std::size_t>(idx[k])];
      if (k > 0) ImGui::SameLine(0, k == 2 && kind == oi::GroupKind::Rectangle ? 10 : gap);
      if (!before[k].empty()) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(col::vec(col::kTextDim), "%s", before[k].c_str());
        ImGui::SameLine(0, gap);
      }
      ImGui::PushID(static_cast<int>(k));
      ImGui::SetNextItemWidth(box);
      const std::string* words = named_words(d.named, next[k]);
      std::string fmt;
      if (words) fmt = literal(*words);
      else if (d.type == oi::ParamType::Int) fmt = "%d";
      else fmt = "%.6g";
      if (!flat && !words && !d.units.empty() && kind != oi::GroupKind::Place && kind != oi::GroupKind::Angles) fmt += (d.units == "deg" ? "" : " ") + literal(units_shown(d.units));
      bool edited = false;
      if (d.type == oi::ParamType::Int) {
        std::int64_t x = std::get<std::int64_t>(next[k]);
        std::int64_t lo = d.min < d.max ? static_cast<std::int64_t>(d.min) : std::numeric_limits<std::int64_t>::min() / 2;
        std::int64_t hi = d.min < d.max ? static_cast<std::int64_t>(d.max) : std::numeric_limits<std::int64_t>::max() / 2;
        // A rectangle stays on its sensor.
        if (sensor.width > 0 && !words) {
          const bool horizontal = g.parts[k].first == "x" || g.parts[k].first == "width";
          hi = std::min<std::int64_t>(hi, horizontal ? sensor.width : sensor.height);
        }
        if (fmt == "%d") fmt = "%lld";
        const std::int64_t before_x = std::get<std::int64_t>(next[k]);
        edited = ImGui::DragScalar("##n", ImGuiDataType_S64, &x, 1.0f, &lo, &hi, fmt.c_str(), ImGuiSliderFlags_AlwaysClamp);
        if (edited) {
          next[k] = x;
          // A rectangle resized keeps its center (its edge moves by half the change).
          if (kind == oi::GroupKind::Rectangle && (k == 2 || k == 3) && std::holds_alternative<std::int64_t>(next[k - 2]) &&
              std::get<std::int64_t>(next[k - 2]) >= 0 && before_x > 0) {
            next[k - 2] = std::max<std::int64_t>(0, std::get<std::int64_t>(next[k - 2]) - (x - before_x) / 2);
          }
        }
      } else {
        double x = std::get<double>(next[k]) - d.shown_offset;  // shown from where the setting says (ParamDesc::shown_offset)
        const double lo = d.min < d.max ? d.min - d.shown_offset : -1e12, hi = d.min < d.max ? d.max - d.shown_offset : 1e12;
        const float speed = kind == oi::GroupKind::Place || kind == oi::GroupKind::Angles ? 0.5f  // half a mm or degree a pixel
                            : d.min < d.max ? static_cast<float>((d.max - d.min) / 1000.0) : 0.1f;
        edited = ImGui::DragScalar("##n", ImGuiDataType_Double, &x, speed, &lo, &hi, fmt.c_str(), ImGuiSliderFlags_AlwaysClamp);
        if (edited) next[k] = x + d.shown_offset;
      }
      changed = changed || edited;
      if (ImGui::IsItemActivated()) client_->begin_edit(g.path);
      if (ImGui::IsItemDeactivated()) client_->end_edit(g.path);
      if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
        engaged = true;
        engaged_path_ = g.parts[k].second;
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) group_tooltip(g, lock_note(d));
      if (ImGui::BeginPopupContextItem("reset")) {
        const oi::Value r = reset_value(d);
        if (ImGui::MenuItem(("Reset " + g.parts[k].first + " to " + value_text(r)).c_str())) reset_setting(d.path);
        ImGui::EndPopup();
      }
      ImGui::PopID();
    }
    // A rectangle keeps on its sensor as a whole (its edge plus its size).
    if (changed && sensor.width > 0 && kind == oi::GroupKind::Rectangle && idx.size() == 4) {
      auto clamp_edge = [&](int edge, int size, int limit) {
        if (!std::holds_alternative<std::int64_t>(next[edge]) || std::get<std::int64_t>(next[edge]) < 0) return;
        const std::int64_t s = std::get<std::int64_t>(next[size]);
        next[edge] = std::clamp<std::int64_t>(std::get<std::int64_t>(next[edge]), 0, std::max<std::int64_t>(0, limit - s));
      };
      clamp_edge(0, 2, sensor.width);
      clamp_edge(1, 3, sensor.height);
    }
    if (!after.empty()) {
      ImGui::SameLine(0, gap);
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%s", after.c_str());
    }
    return engaged;
  }

  /// A range (UI-SPEC 13.3): − , a slider with two handles, +; − and + move the handle last used.
  bool draw_range_control(const oi::GroupDesc& g, const std::vector<int>& idx, std::vector<oi::Value>& next, bool& changed,
                          float avail) {
    const auto view = client_->settings();
    const auto& lo_d = view->descriptors()[static_cast<std::size_t>(idx[0])];
    const auto& hi_d = view->descriptors()[static_cast<std::size_t>(idx[1])];
    // One track for both: from the smallest's lowest to the largest's highest.
    const double vmin = std::min(lo_d.min, hi_d.min), vmax = std::max(lo_d.max, hi_d.max);
    const bool ints = lo_d.type == oi::ParamType::Int;
    const double span = vmax - vmin;
    const int decimals = ints ? 0 : span >= 100 ? 0 : span >= 10 ? 1 : 2;
    const double step = std::pow(10.0, -decimals);
    int& last = range_last_[g.path];
    if (last != 0 && last != 1) last = 1;
    double lo = as_number(next[0]), hi = as_number(next[1]);
    const float bw = ImGui::GetFrameHeight();
    int steps = stepper("\xE2\x88\x92", -1, g.path);
    bool engaged = ImGui::IsItemHovered() || ImGui::IsItemActive();
    ImGui::SameLine(0, 2);
    ImGui::SetNextItemWidth(std::max(60.0f, avail - 2 * (bw + 2)));
    char text[96];
    const std::string units = units_shown(lo_d.units);
    std::snprintf(text, sizeof text, "%.*f\xE2\x80\x93%.*f%s%s", decimals, lo, decimals, hi, units.empty() ? "" : " ", units.c_str());
    bool moved = ui::range_slider("##range", &lo, &hi, vmin, vmax, text, &last);
    if (ImGui::IsItemActivated()) client_->begin_edit(g.path);
    if (ImGui::IsItemDeactivated()) client_->end_edit(g.path);
    engaged = engaged || ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) group_tooltip(g, {});
    if (ImGui::BeginPopupContextItem("reset")) {
      for (int k = 0; k < 2; ++k) {
        const auto& d = k == 0 ? lo_d : hi_d;
        const std::string item = std::string("Reset the ") + (k == 0 ? "smallest" : "largest") + " to " + value_text(reset_value(d));
        if (ImGui::MenuItem(item.c_str())) reset_setting(d.path);
      }
      ImGui::EndPopup();
    }
    ImGui::SameLine(0, 2);
    steps += stepper("+", 1, g.path);
    engaged = engaged || ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (steps != 0) {
      double& v = last == 0 ? lo : hi;
      v = std::round(v / step + steps) * step;
      moved = true;
    }
    if (moved) {
      // Each end within its own range, and never past the other.
      lo = std::clamp(std::round(lo / step) * step, lo_d.min, lo_d.max);
      hi = std::clamp(std::round(hi / step) * step, hi_d.min, hi_d.max);
      if (last == 0) lo = std::min(lo, hi);
      else hi = std::max(hi, lo);
      next[0] = ints ? oi::Value{static_cast<std::int64_t>(std::lround(lo))} : oi::Value{lo};
      next[1] = ints ? oi::Value{static_cast<std::int64_t>(std::lround(hi))} : oi::Value{hi};
      changed = !same_number(next[0], view->snapshot()->value(idx[0])) || !same_number(next[1], view->snapshot()->value(idx[1]));
    }
    if (engaged) engaged_path_ = g.parts[static_cast<std::size_t>(last)].second;
    return engaged;
  }

  /// For the selected slider: how many steps the arrow keys pressed this frame move it (Shift: ten
  /// per press; held keys repeat). Starts an interactive edit on the first press and ends it when
  /// no arrow is held, so a run of presses is logged as one change.
  int nudge_steps(const oi::ParamDesc& d, bool locked) {
    if (nudge_path_ != d.path) return 0;
    const ImGuiIO& io = ImGui::GetIO();
    if (locked || io.WantTextInput || ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId)) return 0;
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
      select_nudge({});
      return 0;
    }
    int n = 0;
    if (ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_UpArrow)) ++n;
    if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_DownArrow)) --n;
    if (io.KeyShift) n *= 10;
    const bool held = ImGui::IsKeyDown(ImGuiKey_RightArrow) || ImGui::IsKeyDown(ImGuiKey_LeftArrow) ||
                      ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_DownArrow);
    if (n != 0 && !nudging_) {
      client_->begin_edit(d.path);
      nudging_ = true;
    }
    if (!held && nudging_) {
      client_->end_edit(d.path);
      nudging_ = false;
    }
    return n;
  }

  /// Which slider the arrow keys move ("" for none: they step playback again).
  void select_nudge(const std::string& path) {
    if (nudging_ && !nudge_path_.empty()) client_->end_edit(nudge_path_);
    nudging_ = false;
    nudge_path_ = path;
  }

  /// The words a value has, if it's one a setting names ("All cores" for 0 threads, UI-SPEC 13.3).
  static const std::string* named_words(const std::vector<oi::NamedValue>& named, const oi::Value& v) {
    for (const auto& n : named) {
      if (same_number(n.value, v)) return &n.words;
    }
    return nullptr;
  }
  static double as_number(const oi::Value& v) {
    if (const auto* d = std::get_if<double>(&v)) return *d;
    if (const auto* i = std::get_if<std::int64_t>(&v)) return static_cast<double>(*i);
    return 0;
  }
  static bool same_number(const oi::Value& a, const oi::Value& b) {
    const bool na = std::holds_alternative<double>(a) || std::holds_alternative<std::int64_t>(a);
    const bool nb = std::holds_alternative<double>(b) || std::holds_alternative<std::int64_t>(b);
    return na && nb ? as_number(a) == as_number(b) : a == b;
  }
  /// A printf format that prints words as they are (no conversions).
  static std::string literal(const std::string& words) {
    std::string out;
    for (char c : words) {
      out += c;
      if (c == '%') out += '%';
    }
    return out;
  }
  /// The decimals a number in this range shows, as sliders show it: one step is the last digit.
  static int decimals_for(const oi::ParamDesc& d) {
    const double span = d.max - d.min;
    return d.type == oi::ParamType::Int ? 0 : span >= 100 ? 0 : span >= 10 ? 1 : 2;
  }

  /// A text that is a list of points ("40 -14 -24; 40 46 -24"): its points, or nothing when it isn't
  /// one (each must have `fields` numbers).
  static std::optional<std::vector<std::vector<double>>> parse_points(const std::string& text, std::size_t fields) {
    std::vector<std::vector<double>> out;
    std::stringstream all(text);
    for (std::string one; std::getline(all, one, ';');) {
      if (one.find_first_not_of(" \t") == std::string::npos) continue;
      std::stringstream in(one);
      std::vector<double> p;
      for (double x; in >> x;) p.push_back(x);
      if (p.size() != fields || !in.eof()) return std::nullopt;
      out.push_back(std::move(p));
    }
    return out;
  }
  static std::string points_text(const std::vector<std::vector<double>>& points) {
    std::string out;
    char b[32];
    for (std::size_t k = 0; k < points.size(); ++k) {
      if (k) out += "; ";
      for (std::size_t f = 0; f < points[k].size(); ++f) {
        std::snprintf(b, sizeof b, "%s%g", f ? " " : "", points[k][f]);
        out += b;
      }
    }
    return out;
  }

  /// Where something points (UI-SPEC 13.3; a light's and a camera's): a choice over the angles the Angles row above has. The combo shows the option the angles
  /// match (the typical head's left eye, right eye or the point between the eyes, from `at`), else *Custom angle*; choosing an eye writes the angles that point
  /// at it from `at`. Nothing is kept but the angles (and a bit of this window's state: Custom picked, or the angles typed, while they match an eye: `key` is
  /// the angles group's path). True when the angles changed.
  bool draw_aim_control(const std::string& key, double& yaw, double& pitch, const oi::Vec3& at, float width, bool& engaged) {
    static const char* const kNames[] = {"At the left eye", "At the right eye", "At the point between the eyes", "Custom angle"};
    const std::optional<oi::AimAt> matched = oi::aim_target_of(at, yaw, pitch);
    const bool custom = !matched || aim_custom_.count(key) != 0;
    bool changed = false;
    ImGui::PushID("aim");
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##aim", kNames[custom ? 3 : static_cast<int>(*matched)])) {
      for (int k = 0; k < 4; ++k) {
        if (!ImGui::Selectable(kNames[k], (k == 3) == custom && (k == 3 || static_cast<int>(*matched) == k))) continue;
        if (k == 3) aim_custom_.insert(key);
        else aim_custom_.erase(key);
        if (k < 3) {
          const oi::AimAngles a = oi::aim_angles(at, oi::aim_place(static_cast<oi::AimAt>(k)));
          yaw = a.yaw;
          pitch = a.pitch;
          changed = true;
        }
      }
      ImGui::EndCombo();
    }
    engaged = engaged || ImGui::IsItemHovered();
    if (ImGui::IsItemHovered()) {
      ui::tooltip("%s", "Fills in the yaw and pitch for the typical head's left eye, right eye or the point between the eyes (not this subject's measured eyes), "
                        "or leaves them to type: yaw + toward the subject's right, pitch + up, 180 and 0 facing the subject.");
    }
    ImGui::PopID();
    return changed;
  }

  /// The place group whose angles are `angles` (its `aim`), or null: what the Aim row under an Angles row looks from.
  const oi::GroupDesc* place_of(const oi::GroupDesc& angles) {
    for (const auto& d : client_->settings()->descriptors()) {
      if (d.group && d.group->kind == oi::GroupKind::Place && d.group->aim == angles.path) return d.group.get();
    }
    return nullptr;
  }
  /// The group with this path, or null.
  const oi::GroupDesc* group_at(const std::string& path) {
    for (const auto& d : client_->settings()->descriptors()) {
      if (d.group && d.group->path == path) return d.group.get();
    }
    return nullptr;
  }

  /// A row under an Angles row whose place says it points (UI-SPEC 13.3: a camera's, a light's): Aim, the combo over the angles, written together when an eye is
  /// chosen.
  void draw_aim_row(const oi::GroupDesc& angles, const oi::GroupDesc& place) {
    const std::vector<int> at = group_parts(place), turn = group_parts(angles);
    if (at.size() != 3 || turn.size() < 2) return;
    const auto view = client_->settings();
    const auto snap = view->snapshot();
    bool locked = false;
    for (int i : turn) locked = locked || setting_locked(view->descriptors()[static_cast<std::size_t>(i)]);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::vec(locked ? col::kTextFaint : col::kTextDim), "Aim");
    ImGui::TableSetColumnIndex(1);
    double yaw = as_number(snap->value(turn[0])), pitch = as_number(snap->value(turn[1]));
    const oi::Vec3 from{as_number(snap->value(at[0])), as_number(snap->value(at[1])), as_number(snap->value(at[2]))};
    bool engaged = false;
    ImGui::BeginDisabled(locked);
    if (draw_aim_control(angles.path, yaw, pitch, from, ImGui::GetContentRegionAvail().x - ui::reset_button_width(), engaged)) {
      client_->set_together({{angles.parts[0].second, yaw}, {angles.parts[1].second, pitch}}, [this](const oi::Client::Reply& r) {
        if (!r.ok) notify(r.error, true);
      });
    }
    ImGui::EndDisabled();
    if (engaged) engaged_path_ = angles.parts[0].second;
  }

  /// The rig's lights (UI-SPEC 13.3): a block per light, as a camera's card has it (Place, Angles, Aim; then its beam), the last with a button to remove it, and
  /// Add. The settings are declared like a camera's: the rows are the generic ones.
  void draw_rig_lights(const std::function<void(const char*, const std::vector<std::string>&, size_t)>& rows) {
    const auto view = client_->settings();
    const auto snap = view->snapshot();
    const int ci = snap->index_of(oi::kRigLights);
    if (ci < 0) return;
    const CountControl lights = light_count_control();
    const int count = lights.count;
    if (count == 0) ui::caption("None.");
    for (int n = 1; n <= count; ++n) {
      ImGui::PushID(n);
      if (n > 1) {  // a thin line between one light and the next
        const ImVec2 p = ImGui::GetCursorScreenPos();
        ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 3), ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y + 3), col::kBorder);
        ImGui::Dummy(ImVec2(0, 8));
      }
      const float x0 = ImGui::GetCursorPosX(), full = ImGui::GetContentRegionAvail().x;
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kText), "Light %d", n);
      draw_remove_button(lights, n, x0, full);
      const std::string p = oi::light_rig_prefix(n);
      rows("##light", {p + "x", p + "yaw", p + "beam"}, p.size());
      ImGui::PopID();
    }
  }

  /// A list of points (UI-SPEC 13.3): the fields' names above, a row of number boxes per point with
  /// a button to remove it, then Add. Written back as the text it's stored as, as one change.
  bool draw_points_control(const oi::ParamDesc& d, const std::string& text, bool locked, bool modified, const oi::Value& reset) {
    ImGui::PushID(d.path.c_str());
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float avail = ImGui::GetContentRegionAvail().x - ui::reset_button_width();
    const std::size_t nf = d.points.size();
    auto points = parse_points(text, nf);
    bool engaged = false;
    ImGui::BeginDisabled(locked);
    if (!points) {
      // Not a list it can read: the text, to fix by hand.
      char buf[512];
      std::snprintf(buf, sizeof buf, "%s", text.c_str());
      ImGui::SetNextItemWidth(avail);
      if (ImGui::InputText("##text", buf, sizeof buf, ImGuiInputTextFlags_EnterReturnsTrue)) set_setting(d.path, oi::Value(std::string(buf)));
      ImGui::EndDisabled();
      ui::caption("Not a list of %zu numbers per point: \"x y z; x y z\".", nf);
      ImGui::PopID();
      return ImGui::IsItemHovered();
    }
    const float gap = ImGui::GetStyle().ItemSpacing.x;
    const float number_w = ImGui::CalcTextSize("00").x + 4;
    const float remove_w = ImGui::GetFrameHeight();
    const float box = std::max(44.0f, (avail - number_w - remove_w - gap * static_cast<float>(nf + 1)) / static_cast<float>(nf));
    const float x0 = ImGui::GetCursorPosX();
    // The fields' names, over their boxes.
    for (std::size_t f = 0; f < nf; ++f) {
      if (f > 0) ImGui::SameLine(0, 0);
      ImGui::SetCursorPosX(x0 + number_w + gap + static_cast<float>(f) * (box + gap));
      ImGui::TextColored(col::vec(col::kTextDim), "%s", d.points[f].c_str());
    }
    if (points->empty()) ui::caption("None.");
    bool changed = false;
    int remove = -1;
    const std::string fmt = "%.6g" + (d.units.empty() ? std::string() : " " + literal(d.units));
    for (std::size_t k = 0; k < points->size(); ++k) {
      ImGui::PushID(static_cast<int>(k));
      ImGui::SetCursorPosX(x0);
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%zu", k + 1);
      for (std::size_t f = 0; f < nf; ++f) {
        ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(x0 + number_w + gap + static_cast<float>(f) * (box + gap));
        ImGui::SetNextItemWidth(box);
        ImGui::PushID(static_cast<int>(f));
        changed = ImGui::DragScalar("##f", ImGuiDataType_Double, &(*points)[k][f], 0.5f, nullptr, nullptr, fmt.c_str()) || changed;
        if (ImGui::IsItemActivated()) client_->begin_edit(d.path);
        if (ImGui::IsItemDeactivated()) client_->end_edit(d.path);
        engaged = engaged || ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled)) {
          setting_tooltip(d, modified, reset);
        }
        ImGui::PopID();
      }
      ImGui::SameLine(0, gap);
      if (ui::icon_button("remove", Icon::Close, nullptr, Tone::Ghost, true, remove_w)) remove = static_cast<int>(k);
      if (ImGui::IsItemHovered()) ui::tooltip("Remove this one.");
      ImGui::PopID();
    }
    if (remove >= 0) {
      points->erase(points->begin() + remove);
      changed = true;
    }
    ImGui::SetCursorPosX(x0);
    if (ui::icon_button("add", Icon::Plus, "Add", Tone::Neutral)) {
      // A copy of the last one, to change: lights usually come in pairs, mirrored.
      points->push_back(points->empty() ? std::vector<double>(nf, 0.0) : points->back());
      changed = true;
    }
    // Greyed while tracking (a setting read when tracking starts): the setting's tooltip says so.
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) setting_tooltip(d, modified, reset);
    ImGui::EndDisabled();
    if (changed) set_setting(d.path, oi::Value(points_text(*points)));
    const std::string help = "Reset to " + (std::get<std::string>(reset).empty() ? std::string("none") : std::get<std::string>(reset));
    if (ui::reset_button("##reset", modified && !locked, help.c_str(), ui::reset_spacing(right))) reset_setting(d.path);
    ImGui::PopID();
    if (engaged) engaged_path_ = d.path;
    return engaged;
  }

  /// − or + beside a slider (UI-SPEC 13.3): a press is one step, held it repeats, Shift ten. A run
  /// of presses is one edit of `path`. Returns the steps to take (0: none).
  int stepper(const char* id, int dir, const std::string& path) {
    const float bw = ImGui::GetFrameHeight();
    ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, true);
    const bool pressed = ImGui::Button(id, ImVec2(bw, 0));
    ImGui::PopItemFlag();
    if (ImGui::IsItemActivated()) client_->begin_edit(path);
    if (ImGui::IsItemDeactivated()) client_->end_edit(path);
    stepper_engaged_ = stepper_engaged_ || ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
      ui::tooltip(dir < 0 ? "One step less (Shift: ten). Hold to repeat." : "One step more (Shift: ten). Hold to repeat.");
    }
    return pressed ? dir * (ImGui::GetIO().KeyShift ? 10 : 1) : 0;
  }

  bool draw_setting_control(const oi::ParamDesc& d, const oi::Value& v, bool locked, bool modified, const oi::Value& reset) {
    if (d.group) return draw_group_control(*d.group);
    if (d.type == oi::ParamType::Text && !d.points.empty() && std::holds_alternative<std::string>(v)) {
      return draw_points_control(d, std::get<std::string>(v), locked, modified, reset);
    }
    ImGui::PushID(d.path.c_str());
    // A path (a declared folder or file): a browse button between the field and the reset.
    const bool path = d.type == oi::ParamType::Text && !d.path_kind.empty();
    const bool number = d.type == oi::ParamType::Double || d.type == oi::ParamType::Int;
    // Sliders (UI-SPEC 8.1, 13.3): the default for a number with a range, with − and + at its ends.
    // A typed number (a port, a camera's index) is a box to type in instead.
    const bool slider = number && !d.typed && d.min < d.max && (d.type == oi::ParamType::Double || d.max - d.min <= 100000);
    const bool typed = number && !slider;
    // Every control's reset sits at the row's right end, whatever the control (UI-SPEC 13.3).
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float pin_w = control_pin_ ? ImGui::GetFontSize() + 8.0f : 0.0f;  // the pin beside the +, if asked
    const float avail = ImGui::GetContentRegionAvail().x - ui::reset_button_width() - (path ? browse_width() : 0.0f) - pin_w;
    const float bw = ImGui::GetFrameHeight();
    const std::string* words = named_words(d.named, v);
    ImGui::BeginDisabled(locked);
    int steps = 0;
    stepper_engaged_ = false;
    if (slider || typed) {
      // − and + at its ends, the same for a slider and a typed number.
      steps += stepper("\xE2\x88\x92", -1, d.path);  // −
      ImGui::SameLine(0, 2);
      ImGui::SetNextItemWidth(slider ? std::max(40.0f, avail - 2 * (bw + 2)) : std::min(avail - 2 * (bw + 2), 140.0f));
    } else {
      ImGui::SetNextItemWidth(avail);
    }
    bool changed = false;
    oi::Value nv = v;
    char fmt[96];
    // Sliders: a double-click types a value (as Ctrl/Cmd-click does); a click selects the slider,
    // and then the arrows nudge it by one step (Shift: ten), until Esc or a click elsewhere.
    if (slider && type_path_ == d.path) {
      ImGui::SetKeyboardFocusHere();  // turns the slider into a text field
      type_path_.clear();
    }
    const int decimals = decimals_for(d);
    switch (d.type) {
      case oi::ParamType::Double: {
        double x = std::get<double>(v) - d.shown_offset;  // shown from where the setting says (ParamDesc::shown_offset)
        const double lo = d.min - d.shown_offset, hi = d.max - d.shown_offset;
        const char* digits = decimals == 0 ? "%.0f" : decimals == 1 ? "%.1f" : "%.2f";
        if (words) {
          std::snprintf(fmt, sizeof fmt, "%s", literal(*words).c_str());
        } else {
          std::snprintf(fmt, sizeof fmt, "%s%s%s", slider ? digits : "%.6g", d.units.empty() ? "" : " ", literal(d.units).c_str());
        }
        if (slider) {
          changed = ImGui::SliderScalar("##v", ImGuiDataType_Double, &x, &lo, &hi, fmt);
          steps += nudge_steps(d, locked);
        } else {
          changed = ImGui::InputDouble("##v", &x, 0, 0, fmt);
          if (changed && d.min < d.max && (x < lo || x > hi)) changed = false;  // not until it's in range
        }
        nv = x + d.shown_offset;
        break;
      }
      case oi::ParamType::Int: {
        int x = static_cast<int>(std::get<std::int64_t>(v));
        if (words) {
          std::snprintf(fmt, sizeof fmt, "%s", literal(*words).c_str());
        } else {
          std::snprintf(fmt, sizeof fmt, "%%d%s%s", d.units.empty() ? "" : " ", literal(d.units).c_str());
        }
        if (slider) {
          changed = ImGui::SliderInt("##v", &x, static_cast<int>(d.min), static_cast<int>(d.max), fmt);
          steps += nudge_steps(d, locked);
        } else {
          changed = ImGui::InputInt("##v", &x, 0, 0);
          if (changed && d.min < d.max && (x < d.min || x > d.max)) changed = false;  // not until it's in range
        }
        nv = static_cast<std::int64_t>(x);
        break;
      }
      case oi::ParamType::Bool: {
        bool x = std::get<bool>(v);
        if (!d.words.empty()) {
          ImGui::SetNextItemWidth(avail);
          if (ImGui::BeginCombo("##v", d.words[x ? 1 : 0].c_str())) {
            for (int k = 0; k < 2; ++k) {
              if (ImGui::Selectable(d.words[static_cast<std::size_t>(k)].c_str(), (k == 1) == x) && (k == 1) != x) {
                x = k == 1;
                changed = true;
              }
            }
            ImGui::EndCombo();
          }
        } else {
          changed = ImGui::Checkbox("##v", &x);
        }
        nv = x;
        break;
      }
      case oi::ParamType::Choice: {
        // Each choice by its words when the setting names it ("Binocular" for binocular).
        const std::string& cur = std::get<std::string>(v);
        if (d.turns) {
          // Clockwise turns (a camera's rotation): side by side, each an up arrow turned by it (ParamDesc::turns).
          std::vector<int> degrees;
          int at = 0;
          for (std::size_t k = 0; k < d.choices.size(); ++k) {
            degrees.push_back(std::atoi(d.choices[k].c_str()));
            if (d.choices[k] == cur) at = static_cast<int>(k);
          }
          const float cell_right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
          if (ui::turns("##v", degrees.data(), static_cast<int>(degrees.size()), &at)) {
            nv = d.choices[static_cast<std::size_t>(at)];
            changed = true;
          }
          // What the arrow is, to the right when there's room (drawn, not an item: the row's hover and edits stay the buttons').
          constexpr const char* kArrowNote = "arrow: the camera's up";
          const ImVec2 end = ImGui::GetItemRectMax(), top = ImGui::GetItemRectMin();
          const ImVec2 size = ImGui::CalcTextSize(kArrowNote);
          if (end.x + 14 + size.x <= cell_right) {
            ImGui::GetWindowDrawList()->AddText(ImVec2(end.x + 14, top.y + ((end.y - top.y) - size.y) * 0.5f), col::kTextDim, kArrowNote);
          }
        } else if (ImGui::BeginCombo("##v", words ? words->c_str() : cur.c_str())) {
          for (const auto& c : d.choices) {
            const std::string* said = named_words(d.named, oi::Value(c));
            if (ImGui::Selectable(said ? said->c_str() : c.c_str(), c == cur)) {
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
    if (slider) {
      if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) type_path_ = d.path;
      if (ImGui::IsItemActivated()) select_nudge(d.path);
      if (nudge_path_ == d.path) {
        nudge_frame_ = ImGui::GetFrameCount();
        // Selected: an accent outline, so it's clear where the arrows go.
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), col::kAccent, 3.0f, 0, 1.5f);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsItemHovered()) select_nudge({});
      }
    }
    // Interactive edits (spec 13.4): values apply live, only start and end are logged. A run of
    // arrow presses is one edit too.
    if (ImGui::IsItemActivated()) client_->begin_edit(d.path);
    if (ImGui::IsItemDeactivated()) client_->end_edit(d.path);
    bool engaged = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_DelayNormal)) {
      setting_tooltip(d, modified, reset);
    }
    if (ImGui::BeginPopupContextItem("reset")) {
      ImGui::BeginDisabled(!modified || locked);
      const std::string item = "Reset to " + shown_text(d, reset);
      if (ImGui::MenuItem(item.c_str())) reset_setting(d.path);
      ImGui::EndDisabled();
      ImGui::EndPopup();
    }
    if (slider || typed) {
      ImGui::SameLine(0, 2);
      steps += stepper("+", 1, d.path);
      engaged = engaged || stepper_engaged_;  // hovering the − or the + engages the setting, as its slider does
      if (control_pin_) {
        ImGui::SameLine(0, 4);
        control_pin_();
        engaged = engaged || ImGui::IsItemHovered() || ImGui::IsItemActive();
      }
      if (steps != 0) {
        // One step is the last digit shown; within the range, if there is one.
        const bool ranged = d.min < d.max;
        if (d.type == oi::ParamType::Double) {
          const double step = std::pow(10.0, -decimals);
          double x = std::round((std::get<double>(v) - d.shown_offset) / step + steps) * step;
          if (ranged) x = std::clamp(x, d.min - d.shown_offset, d.max - d.shown_offset);
          nv = x + d.shown_offset;
        } else {
          std::int64_t x = std::get<std::int64_t>(v) + steps;
          if (ranged) x = std::clamp<std::int64_t>(x, static_cast<std::int64_t>(d.min), static_cast<std::int64_t>(d.max));
          nv = x;
        }
        changed = true;
      }
    }
    if (changed) set_setting(d.path, nv);
    ImGui::EndDisabled();
    // A typed number that names something: its words beside the box.
    if (typed && words) {
      ImGui::SameLine(0, 8);
      ImGui::AlignTextToFramePadding();
      ImGui::TextColored(col::vec(col::kTextDim), "%s", words->c_str());
    }
    if (path) {
      const std::string chosen =
          browse_button("browse", d.path_kind == "folder", std::get<std::string>(v), d.file_types, !locked);
      if (!chosen.empty()) set_setting(d.path, oi::Value(chosen));
    }
    // A small reset button at the end of the row, when the value differs.
    const std::string help = "Reset to " + shown_text(d, reset) + (d.units.empty() ? "" : " " + d.units);
    if (ui::reset_button("##reset", modified && !locked, help.c_str(), ui::reset_spacing(right))) reset_setting(d.path);
    ImGui::PopID();
    if (engaged) engaged_path_ = d.path;
    return engaged;
  }

  /// A value as the interface shows it: a distance with `shown_offset` from where it is shown (value_text for the rest).
  static std::string shown_text(const oi::ParamDesc& d, const oi::Value& v) {
    if (const auto* x = std::get_if<double>(&v); x && d.shown_offset != 0.0) return value_text(oi::Value(*x - d.shown_offset));
    return value_text(v);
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

  void setting_tooltip(const oi::ParamDesc& d, bool modified, const oi::Value& reset) {
    std::string text = d.help.empty() ? humanize(d.path) : d.help;
    if (!d.units.empty()) text += "\nUnits: " + d.units;
    if (d.shown_offset != 0.0) {
      char note[96];
      std::snprintf(note, sizeof note, "\nShown %g mm less than it is kept (kept from the eyes' centers).", d.shown_offset);
      text += note;
    }
    if (modified) text += "\nProfile value: " + shown_text(d, reset) + " (the arrow at the right, or right-click, resets it)";
    if (const std::string lock = lock_note(d); !lock.empty()) text += "\n" + lock;
    if ((d.type == oi::ParamType::Double || d.type == oi::ParamType::Int) && d.min < d.max) {
      text += "\nDouble-click to type a value. Click it, then \xE2\x86\x90 \xE2\x86\x92 to nudge (Shift: ten steps).";
    }
    text += "\n" + d.path;
    ui::tooltip("%s", text.c_str());
  }

  // ---- Calibrate (UI-SPEC 5.4) ----
  // The procedures of the calibrations in use, the models in effect, and where the eyes
  // look on the targets. Targets are shown full screen (draw_target_window), on a second screen
  // when there is one; a stimulus program can show them instead (calibration.status, events).

  /// A head move in words: "2.0 mm left, 1.5 mm down, 3.0 mm forward, roll +2.0°".
  static std::string head_move_text(const oi::Json& d) {
    if (!d.is_object()) return {};
    const double l = d.value("left_mm", 0.0), u = d.value("up_mm", 0.0), f = d.value("forward_mm", 0.0), r = d.value("roll_deg", 0.0);
    char buf[160];
    std::snprintf(buf, sizeof buf, "%.1f mm %s, %.1f mm %s, %.1f mm %s, roll %+.1f°", std::abs(l), l >= 0 ? "left" : "right", std::abs(u),
                  u >= 0 ? "up" : "down", std::abs(f), f >= 0 ? "forward" : "back", std::abs(r) < 0.05 ? 0.0 : r);
    return buf;
  }

  /// How closely the slip step had predicted a correction's move since the last fit (PLUGINS-SPEC 8.11).
  static std::string slip_gap_text(const oi::Json& correction) {
    const oi::Json slip = correction.value("slip", oi::Json());
    const oi::Json last = correction.value("since_last", oi::Json());
    if (!slip.is_object() || !last.is_object()) return "no slip step";
    const double mm = std::max(std::abs(last.value("left_mm", 0.0) - slip.value("left_mm", 0.0)),
                               std::abs(last.value("up_mm", 0.0) - slip.value("up_mm", 0.0)));
    const double deg = std::abs(last.value("roll_deg", 0.0) - slip.value("roll_deg", 0.0));
    char buf[96];
    std::snprintf(buf, sizeof buf, "the slip step had it within %.2f mm and %.1f°", mm, deg);
    return buf;
  }

  /// The head model's lines in Models in effect (PLUGINS-SPEC 8.11): when and how the head was calibrated, how far it has moved since,
  /// and each correction, a sample of the head's displacement, closed.
  void draw_head_model_lines(const oi::Json& m) {
    const oi::Json values = m.value("values", oi::Json::object());
    const oi::Json at = values.value("at_calibration", oi::Json());
    if (!at.is_object()) return;
    ImGui::PushTextWrapPos(0);
    ui::caption("Calibrated %s · %s", at.value("time", "").c_str(), at.value("by", "").c_str());
    const oi::Json corrections = values.value("corrections", oi::Json::array());
    if (!corrections.is_array() || corrections.empty()) {
      ui::caption("The head is where it was calibrated.");
      ImGui::PopTextWrapPos();
      return;
    }
    const oi::Json& last = corrections.back();
    ui::caption("Corrected %s: the head moved %s since the calibration", last.value("time", "").c_str(),
                head_move_text(last.value("since_calibration", oi::Json())).c_str());
    const std::string label = "Corrections (" + std::to_string(corrections.size()) + ")##corrections";
    if (ImGui::TreeNode(label.c_str())) {
      for (auto it = corrections.rbegin(); it != corrections.rend(); ++it) {  // the newest first
        ui::caption("%s · %s · %s", it->value("time", "").c_str(), head_move_text(it->value("since_calibration", oi::Json())).c_str(),
                    slip_gap_text(*it).c_str());
      }
      ImGui::TreePop();
    }
    ImGui::PopTextWrapPos();
  }

  /// The eye model's second stage (PLUGINS-SPEC 8.5.3) in Models in effect, after the fit: per eye whether it is applied (or why not), and per target
  /// where the eye was asked to look, the model's own error there, the stage's on the targets it was fitted on and on the one left out, and what it adds.
  /// What the record holds (`second_stage` in each eye's values), read where it is, so the table is of the model in effect and stays while it is.
  void draw_second_stage(const oi::Json& m) {
    const oi::Json values = m.value("values", oi::Json::object());
    auto stage_of = [&](const char* eye) -> const oi::Json* {
      if (!values.contains(eye) || !values[eye].is_object() || !values[eye].contains("second_stage")) return nullptr;
      return &values[eye]["second_stage"];
    };
    if (!stage_of("left") && !stage_of("right")) return;
    if (!ImGui::TreeNodeEx("Second stage##secondstage", ImGuiTreeNodeFlags_DefaultOpen)) return;
    auto degrees = [](const oi::Json& v) -> std::string {
      if (!v.is_number()) return "\xE2\x80\x93";  // not scored: a dash
      char b[32];
      std::snprintf(b, sizeof b, "%.2f\xC2\xB0", v.get<double>());
      return b;
    };
    for (const char* eye : {"left", "right"}) {
      const oi::Json* stage = stage_of(eye);
      if (!stage) continue;
      const std::string order = stage->value("order", "");
      const bool applied = stage->value("applied", false);
      const oi::Json each = stage->value("per_target", oi::Json::array());
      const std::string name = std::string(eye) == "left" ? "Left eye" : "Right eye";
      ImGui::PushTextWrapPos(0);
      if (!each.is_array() || each.empty()) {  // not fitted: too few targets, or nothing to fit
        ImGui::TextColored(col::vec(col::kWarn), "%s \xC2\xB7 %s: not applied: %s", name.c_str(), order.c_str(), stage->value("why", "").c_str());
        ImGui::PopTextWrapPos();
        continue;
      }
      char head[200];
      std::snprintf(head, sizeof head, "%s \xC2\xB7 %s, penalty %g \xC2\xB7 %s", name.c_str(), order.c_str(), stage->value("lambda", 0.0),
                    applied ? "applied" : "not applied");
      ImGui::TextColored(col::vec(applied ? col::kGood : col::kWarn), "%s", head);
      if (!applied) ui::caption("%s", stage->value("why", "").c_str());
      ui::caption("Targets as this eye sees them (parallax: the center is not 0\xC2\xB0 for each eye); the center is shown again last, a target of its own.");
      ImGui::PopTextWrapPos();
      const std::string table_id = std::string("##stage_") + eye;
      if (ImGui::BeginTable(table_id.c_str(), 5, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
        ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableSetupColumn("Model's error", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Stage, fitted", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Stage, left out", ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn("Adds (h, v)", ImGuiTableColumnFlags_WidthStretch, 1.5f);
        ImGui::TableHeadersRow();
        for (const auto& t : each) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::Text("%+.1f, %+.1f\xC2\xB0", t.value("h", 0.0), t.value("v", 0.0));
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(degrees(t.value("model_deg", oi::Json())).c_str());
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(degrees(t.value("fitted_deg", oi::Json())).c_str());
          ImGui::TableNextColumn();
          const oi::Json held = t.value("held_out_deg", oi::Json());
          const bool worse = held.is_number() && held.get<double>() > t.value("model_deg", 0.0);  // left out, the stage did worse than the model alone
          ImGui::TextColored(col::vec(worse ? col::kWarn : col::kText), "%s", degrees(held).c_str());
          ImGui::TableNextColumn();
          ImGui::Text("%+.2f, %+.2f\xC2\xB0", t.value("correction_h", 0.0), t.value("correction_v", 0.0));
        }
        const oi::Json rms = stage->value("rms_deg", oi::Json::object());  // the targets together, each counting once
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextColored(col::vec(col::kTextDim), "All, rms");
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(degrees(rms.value("model", oi::Json())).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(degrees(rms.value("fitted", oi::Json())).c_str());
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(degrees(rms.value("held_out", oi::Json())).c_str());
        ImGui::TableNextColumn();
        ImGui::TextColored(col::vec(col::kTextDim), "up to %.2f\xC2\xB0", stage->value("max_correction_deg", 0.0));
        ImGui::EndTable();
      }
      if (stage->value("large", false)) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col::vec(col::kWarn), "%s: the model is wrong here: the stage adds up to %.2f\xC2\xB0 in the range the targets covered.",
                           name.c_str(), stage->value("max_correction_deg", 0.0));
        ImGui::PopTextWrapPos();
      }
      ImGui::Spacing();
    }
    ImGui::TreePop();
  }

  /// The estimate of a model's error on frames it was not fitted on (PLUGINS-SPEC 8.8.6) in Models in effect: how it was made, a row per
  /// target (where it was, each eye's error there, and whether it was scored by extrapolation) and the totals, and with passes each
  /// pass's. What the record holds (`quality.estimate`), so it stays while the model is in effect; not estimated says why.
  void draw_estimate(const oi::Json& m) {
    const oi::Json quality = m.value("quality", oi::Json::object());
    if (!quality.is_object() || !quality.contains("estimate") || !quality["estimate"].is_object()) return;
    const oi::Json& est = quality["estimate"];
    if (!est.value("estimated", false)) {
      ImGui::PushTextWrapPos(0);
      ui::caption("Error not estimated: %s", est.value("why", "").c_str());
      ImGui::PopTextWrapPos();
      return;
    }
    if (!ImGui::TreeNodeEx("Estimated error##estimate", ImGuiTreeNodeFlags_DefaultOpen)) return;
    static const char* const kKeys[] = {"left", "right", "both"};
    std::vector<const char*> keys;
    for (const char* k : kKeys) {
      if (est.value("error_deg", oi::Json::object()).contains(k)) keys.push_back(k);
    }
    auto degrees = [](const oi::Json& v) -> std::string {
      if (!v.is_number()) return "\xE2\x80\x93";  // not scored: a dash
      char b[32];
      std::snprintf(b, sizeof b, "%.2f\xC2\xB0", v.get<double>());
      return b;
    };
    ImGui::PushTextWrapPos(0);
    ui::caption("%s.", est.value("label", "").c_str());
    if (est.contains("note")) ImGui::TextColored(col::vec(col::kWarn), "%s", est.value("note", "").c_str());
    ui::caption("Targets as shown, from between the eyes. Each is scored on the median of the frames collected there, against where that eye should look.");
    ImGui::PopTextWrapPos();
    if (ImGui::BeginTable("##estimate", static_cast<int>(keys.size()) + 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
      ImGui::TableSetupColumn("Target", ImGuiTableColumnFlags_WidthStretch, 1.5f);
      for (const char* k : keys) ImGui::TableSetupColumn(k, ImGuiTableColumnFlags_WidthStretch, 1.0f);
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthStretch, 1.2f);
      ImGui::TableHeadersRow();
      for (const auto& t : est.value("per_target", oi::Json::array())) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::Text("%+.1f, %+.1f\xC2\xB0", t.value("h", 0.0), t.value("v", 0.0));
        for (const char* k : keys) {
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(degrees(t.value(std::string(k) + "_deg", oi::Json())).c_str());
        }
        ImGui::TableNextColumn();
        if (t.value("extrapolated", false)) ImGui::TextColored(col::vec(col::kTextDim), "extrapolated");
      }
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextColored(col::vec(col::kTextDim), "All, rms");
      for (const char* k : keys) {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(degrees(est["error_deg"].value(k, oi::Json())).c_str());
      }
      ImGui::TableNextColumn();
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::TextColored(col::vec(col::kTextDim), "Largest");
      for (const char* k : keys) {
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(degrees(est.value("max_deg", oi::Json::object()).value(k, oi::Json())).c_str());
      }
      ImGui::TableNextColumn();
      ImGui::EndTable();
    }
    // With passes: what each pass left out gave, so the pass in which something moved is seen.
    const oi::Json passes = est.value("per_pass", oi::Json::array());
    if (passes.is_array() && !passes.empty()) {
      std::string said;
      for (const auto& p : passes) {
        said += (said.empty() ? "" : " \xC2\xB7 ") + std::to_string(p.value("pass", 0) + 1) + ": ";
        std::string part;
        for (const char* k : keys) part += (part.empty() ? "" : ", ") + degrees(p.value(std::string(k) + "_deg", oi::Json()));
        said += part;
      }
      ImGui::PushTextWrapPos(0);
      ui::caption("Each pass left out (%s): %s", [&] { std::string n; for (const char* k : keys) n += (n.empty() ? "" : ", ") + std::string(k); return n; }().c_str(), said.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::TreePop();
  }

  /// The eye model's second stage (PLUGINS-SPEC 8.5.3) in a model's quality: its error on the targets left out beside the model's own
  /// (which `error` says), and, said, when it was not fitted or adds a lot (the model is wrong there).
  static std::string second_stage_text(const oi::Json& q) {
    if (!q.contains("second_stage") || !q["second_stage"].is_object()) return {};
    std::string out, trouble;
    char buf[200];
    for (const auto& [eye, v] : q["second_stage"].items()) {
      if (!v.is_object()) continue;
      const std::string order = v.value("order", "");
      if (!v.value("applied", false)) {  // not fitted, or fitted and not kept: its reason is its own
        trouble += " · second stage (" + order + ") not applied on the " + eye + " eye: " + v.value("why", "");
        continue;
      }
      if (out.empty()) out = " · second stage " + order + ", on targets left out:";
      if (const oi::Json held = v.value("held_out_deg", oi::Json()); held.is_number()) {
        std::snprintf(buf, sizeof buf, " %.2f° %s,", held.get<double>(), eye.c_str());
        out += buf;
      }
      if (v.value("large", false)) {
        std::snprintf(buf, sizeof buf, " · the second stage adds up to %.2f° on the %s eye: the model is wrong here", v.value("max_correction_deg", 0.0), eye.c_str());
        trouble += buf;
      }
    }
    if (!out.empty() && out.back() == ',') out.pop_back();
    return out + trouble;
  }

  /// A short summary of a model's quality, for people.
  static std::string quality_text(const oi::Json& q) {
    // A model without a quality (the torsion reference's is null) has nothing to say; value() on
    // anything but an object throws.
    if (!q.is_object()) return {};
    char buf[128];
    // What one target found after a grid (PLUGINS-SPEC 8.8), and an average eye's map.
    std::string drift;
    if (q.contains("drift_deg") && q["drift_deg"].is_object()) {
      for (const auto& [eye, v] : q["drift_deg"].items()) {
        if (!v.is_number()) continue;
        std::snprintf(buf, sizeof buf, " %.2f° %s,", v.get<double>(), eye.c_str());
        drift += buf;
      }
      if (!drift.empty()) {
        drift.pop_back();
        drift = "drift" + drift;
      }
    }
    if (q.value("default", false)) return "an average eye, placed by one target";
    if (const oi::Json iris = q.value("by_iris", oi::Json()); iris.is_object()) {
      // From eye movements (PLUGINS-SPEC 8.8.4): how well each globe is known, from other reference moments.
      std::string placed = "placed by the iris";
      for (const auto& [eye, v] : iris.items()) {
        if (const oi::Json sp = v.value("spread", oi::Json()); sp.is_object()) {
          std::snprintf(buf, sizeof buf, ", %s within %.1f px", eye.c_str(), sp.value("px", 0.0));
          placed += buf;
        }
      }
      return drift.empty() ? placed : placed + " · " + drift;
    }
    if (q.value("by_hand", false)) {
      const std::string placed = q.value("zero", false) ? "placed by hand, its zero on the frame" : "placed by hand";
      return drift.empty() ? placed : placed + " · " + drift;
    }
    if (q.contains("error_deg") && q["error_deg"].is_object() && !q["error_deg"].empty()) {
      std::string out = "error";
      for (const auto& [eye, v] : q["error_deg"].items()) {
        std::snprintf(buf, sizeof buf, " %.2f° %s,", v.get<double>(), eye.c_str());
        out += buf;
      }
      out.pop_back();
      out += second_stage_text(q);
      return drift.empty() ? out : out + " · " + drift;
    }
    if (!drift.empty()) return drift;
    if (q.contains("spread_deg")) {
      std::snprintf(buf, sizeof buf, "moved %.1f° while collecting", q["spread_deg"].get<double>());
      return buf;
    }
    return {};
  }

  /// The calibration's own button, between Start and Record (the PI: "the normal calibration probably
  /// diserve its own button in between start/stop and record"): the first calibration's procedure
  /// that shows several targets (Start calibration), as Calibrate's own button runs it; Stop while
  /// a calibration runs.
  void draw_calibrate_button(float big) {
    const oi::Json status = calibration_status();
    if (status.value("active", false)) {
      if (ui::icon_button("calstop", Icon::Stop, "Stop calibrating", Tone::Neutral, true, big, 150)) run("calibration.stop");
      if (ImGui::IsItemHovered()) ui::tooltip("Stops the calibration running (Esc).");
      return;
    }
    const oi::Json list = calibration_list();
    std::string component, procedure, needs, name;
    bool ready = false;
    for (const auto& c : list.value("calibrations", oi::Json::array())) {
      for (const auto& proc : c["procedures"]) {
        if (proc["targets"].size() > 1) {
          component = c.value("name", std::string());
          procedure = proc.value("id", std::string());
          name = proc.value("name", procedure);
          ready = proc.value("ready", true);
          needs = proc.value("needs", std::string());
          break;
        }
      }
      if (!component.empty()) break;
    }
    const bool recording = stats_.state == oi::State::Recording;  // nothing calibrates while recording
    const bool startable = !engine_lost() && running() && !recording && !component.empty() && ready;
    if (ui::icon_button("calibrate", Icon::Play, "Calibrate", Tone::Neutral, startable, big, 150)) {
      run("calibration.start", {{"component", component}, {"procedure", procedure}});
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      const std::string tip = component.empty() ? "No calibration in this profile shows targets: add one in Settings · Processing."
                              : recording        ? "Not while recording: a recording's calibration doesn't change."
                              : !running()       ? "Start tracking first, then calibrate."
                              : !ready           ? needs
                                                 : name + " (" + component + "): the targets one after another, then fitted.";
      ui::tooltip("%s", tip.c_str());
    }
  }

  /// Settings by path, each labelled, in a table as Settings draws them; paths not declared left out.
  void setting_table(const char* id, const std::vector<std::pair<std::string, std::string>>& rows) {
    const auto descs = client_->settings()->descriptors();
    const auto snap = client_->settings()->snapshot();
    if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
    for (const auto& [path, label] : rows) {
      const int i = path.empty() ? -1 : client_->settings()->index_of(path);
      if (i >= 0 && i < static_cast<int>(descs.size())) draw_setting_row(descs[static_cast<std::size_t>(i)], snap->value(i), label);
    }
    ImGui::EndTable();
  }

  struct FlowPort {
    std::string id;
    bool required = true;
  };
  enum class FlowKind { Camera, FrameSet, Eye, Calibrated, Analysis };
  struct FlowNode {
    std::string id;      // the step's ID (PLUGINS-SPEC 18); "camera" for the cameras
    std::string component;  // its component's ID: the catalog's entry
    std::string name;
    FlowKind kind = FlowKind::Eye;
    int order = 0;     // when it runs: cameras, frame-set steps, eye steps, calibrated data, analysis
    /// A step's inputs: the step each comes from ("" none), as connected (PLUGINS-SPEC 18.3).
    /// Boxes that aren't steps (procedures, the display) have none: lines then follow the IDs.
    bool steps = false;
    std::map<std::string, std::string> from;
    /// An eye step: how many eye images it runs on each frame ("× 2, one per eye"), said on its
    /// image input.
    std::string images;
    // 0: every frame; 3: calibration, every frame (after the eyes); 1: during calibration (the
    // target display); 2: after each sample (a step that reads ahead, analysis). Calibration's
    // lanes share a band.
    int lane = 0;
    // A step that reads ahead (PLUGINS-SPEC 23.3): how late its outputs are, and why.
    bool reads_ahead = false;
    double lookahead_ms = 0.0, delay_ms = 0.0, reprocessing_ms = 0.0;
    std::string note;  // under the title: what it runs on ("× 6 images, 3 per eye")
    std::string procedures;  // a fit box's procedures, under its title ("1 target · a grid of targets")
    bool unavailable = false;  // a step whose component isn't here: kept, not run
    std::vector<FlowPort> inputs, outputs;
    std::map<std::string, std::string> model_state;  // model input or output → "fitted 10:42", "default", "none yet"
    int column = 0;
    ImVec2 pos, size;
  };

  /// What the Calibrate tab draws from: the calibrations, the status, the last result.
  struct CalCtx {
    oi::Json list, status, result;
    bool active = false, on_file = false, several = false;
    std::vector<FlowNode> nodes;
  };
  CalCtx calibrate_ctx() {
    CalCtx cx;
    cx.list = calibration_list();
    cx.status = calibration_status();
    cx.result = cx.status.value("result", oi::Json());
    cx.active = cx.status.value("active", false);
    cx.on_file = !stats_.playback.empty();  // a file plays in place of the cameras: nobody is there to look at targets (SPEC 16.2)
    cx.several = cx.list["calibrations"].size() > 1;
    cx.nodes = flow_nodes();
    return cx;
  }

  /// The parts of a procedure's drawing: its button (or progress and Stop), what is wrong with it, its settings, its last result.
  enum : int { kCalButton = 1, kCalNotes = 2, kCalSettings = 4, kCalResult = 8 };

  /// The calibration a row of buttons belongs to, said once after its last button (when the profile has several).
  void draw_calibration_name(const CalCtx& cx, const oi::Json& p) {
    if (!cx.several) return;
    const oi::Json* entry = catalog_entry(p["name"]);
    ImGui::SameLine(0, 10);
    ImGui::AlignTextToFramePadding();
    ui::caption("%s", entry ? entry->value("name", p["name"].get<std::string>()).c_str() : p["name"].get<std::string>().c_str());
  }

  void draw_procedure(const CalCtx& cx, const oi::Json& p, const oi::Json& proc, int parts) {
    const oi::Json& status = cx.status;
    const oi::Json& result = cx.result;
    const bool active = cx.active, on_file = cx.on_file, several = cx.several;
    const std::vector<FlowNode>& nodes = cx.nodes;
    const std::string pname = p["name"];
    const oi::Json* entry = catalog_entry(pname);
    {
      const std::string pid = proc["id"];
      ImGui::PushID((pname + "/" + pid).c_str());
      const std::size_t n = proc["targets"].size();
      // On a file, targets aren't shown: more than one, the subject's fixations (PLUGINS-SPEC 8.8.3).
      const bool on_fixations = on_file && n > 1 && !proc.value("by_hand", false) && !proc.contains("reference");
      // What it makes, and what it needs that nothing tracks.
      std::vector<std::string> missing;
      std::string makes;
      if (entry && entry->contains("procedures")) {
        for (const auto& pc : (*entry)["procedures"]) {
          if (pc.value("id", "") != pid) continue;
          for (const auto& o : pc["outputs"]) makes += (makes.empty() ? "" : ", ") + output_name(o.value("id", ""));
          for (const auto& i : pc["inputs"]) {
            const std::string id = i.value("id", "");
            if (i.value("required", true) && !produced_before(nodes, id, 1000, 1)) missing.push_back(id);
          }
        }
      }
      // The procedure is its button, named as it is (no header: the PI, "don't need the procedure
      // headers"); the calibration it belongs to beside it when there are several.
      const bool mine = active && status.value("component", "") == pname && status.value("procedure", "") == pid;
      const bool taught = proc.contains("reference");  // no targets: the file, start to end (OMLAB-SPEC 5.1)
      const bool by_hand = proc.value("by_hand", false);  // no targets: placed on a frame (PLUGINS-SPEC 8.8.1)
      const bool refines = proc.value("refines", false);  // no targets: refined as the frames come (PLUGINS-SPEC 8.8.4)
      // What it does and makes: a hover hint on its button, not lines on the page.
      std::string explain;
      if (on_fixations) {
        explain = "On this file: the subject's fixations in a stretch of it, grouped by target, each target's angles typed in (the " +
                  std::to_string(n) + " targets' suggested), then fitted as live.";
      } else {
        explain = proc.value("description", "") + (n > 1 ? " " + std::to_string(n) + " targets, the center again last." : "");
      }
      if (!makes.empty()) explain += " Makes: " + makes + ".";
      std::string missing_text;
      for (const auto& m : missing) missing_text += "Needs " + output_name(m) + ", which nothing in this profile tracks." + producer_hint(m, 1000) + " ";
      if (parts & kCalButton) {
      if (mine) {
        char label[96];
        if (refines) {
          std::snprintf(label, sizeof label, "Refining as the frames come · %s", status.value("phase", "").c_str());
        } else if (by_hand) {
          std::snprintf(label, sizeof label, "Placing by hand on frame %llu",
                        static_cast<unsigned long long>(status.value("frame", std::uint64_t{0})));
        } else if (status.contains("window")) {
          // Through a stretch of the file: on fixations (PLUGINS-SPEC 8.8.3), or one target (SPEC 16.9).
          const std::string phase = status.value("phase", "");
          if (phase == "typing") {
            std::snprintf(label, sizeof label, "%d clusters: type in their targets", status.value("targets", 0));
          } else {
            std::snprintf(label, sizeof label, "%s, frames %lld to %lld · %s",
                          status.value("fixations", false) ? "Fixations" : "Looking at it",
                          static_cast<long long>(status["window"][0].get<std::int64_t>()),
                          static_cast<long long>(status["window"][1].get<std::int64_t>()), phase.c_str());
          }
        } else if (taught) {
          std::snprintf(label, sizeof label, "Through the file · %s", status.value("phase", "").c_str());
        } else {
          // The eye that sees it, when one does (PLUGINS-SPEC 20.4).
          const std::string seen = status.value("seen_by", "both");
          const std::string pass = status.value("passes", 1) > 1
                                       ? "Pass " + std::to_string(status.value("pass", 0) + 1) + " of " + std::to_string(status.value("passes", 1)) + " · "
                                       : std::string();
          std::snprintf(label, sizeof label, "%sTarget %d of %d · %s%s", pass.c_str(), status.value("target", 0) + 1,
                        status.value("targets", 0), status.value("phase", "").c_str(),
                        seen == "left" ? " · left eye" : seen == "right" ? " · right eye" : "");
        }
        const float bar_y = ImGui::GetCursorPosY();
        if (run_in_playback_bar()) {
          // The playback bar under the tabs is this run's progress (draw_playback): a second bar here said it twice, and did not stop with it.
          ImGui::AlignTextToFramePadding();
          ImGui::TextUnformatted(label);
        } else {
          ImGui::PushStyleColor(ImGuiCol_PlotHistogram, col::vec(col::kAccent));
          ImGui::ProgressBar(status.value("progress", 0.0f), ImVec2(std::clamp(ImGui::GetContentRegionAvail().x - 400.0f, 200.0f, 520.0f), ImGui::GetFrameHeight()), label);
          ImGui::PopStyleColor();
        }
        ImGui::SameLine();
        ImGui::SetCursorPosY(bar_y);
        if (ui::icon_button("stop", Icon::Stop, "Stop", Tone::Danger, true, 0, 82)) run("calibration.stop");
      } else {
        const bool ready = proc.value("ready", true);
        // On a file every procedure runs: the reference tracker; one target, taking the next frame
        // (SPEC 16.9); more, on the subject's fixations (PLUGINS-SPEC 8.8.3).
        const bool can = !active && missing.empty() && ready && client_->available("calibration.start");
        const std::string label = proc.value("name", pid) + (on_fixations ? ", on fixations" : "");
        if (ui::icon_button("run", Icon::Play, label.c_str(), can ? Tone::Primary : Tone::Neutral, can, 0, 90)) {
          run("calibration.start", {{"component", pname}, {"procedure", pid}});
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          const std::string tip = std::string(active             ? "Another procedure is running."
                            : !client_->available("calibration.start") ? "Not while recording: a recording's calibration doesn't change."
                            : on_fixations && missing.empty() && ready
                                ? "From the frame shown, a minute of the file at most (pause where the calibration starts): "
                                  "it runs through as fast as possible, finds where the subject held their gaze, and groups "
                                  "those fixations by target. Then type in where each target was (the grid's are "
                                  "suggested), discard what isn't one, and fit. Then Reprocess on the playback bar uses it."
                            : !missing.empty() ? missing_text.c_str()
                            : !ready         ? proc.value("needs", std::string("Needs another procedure first.")).c_str()
                            : by_hand        ? (proc.value("description", std::string()) +
                                                " Holds the frame shown. On a file, pause where the eyes show best.")
                                                   .c_str()
                            : refines        ? "Fits the eye model from the eyes' own movements as the frames come, live or "
                                               "a file playing: no targets, nothing asked of the subject. It ends when the "
                                               "eyes have turned enough and the globes have settled; Use it now ends it sooner."
                            : taught         ? "Plays the whole file once, as fast as possible, and fits to the reference "
                                               "tracker's gaze. Then Reprocess uses it."
                            : on_file        ? "Takes the next frame as the subject looking at the center (pause on it, "
                                               "or run it at that moment). Then Reprocess on the playback bar uses it for "
                                               "every frame."
                                                                                                : "Shows the targets and fits when done. Esc stops.");
          ui::tooltip("%s%s%s", tip.c_str(), explain.empty() ? "" : "\n\n", explain.c_str());
        }
      }
      }
      ImGui::PushTextWrapPos(0);
      // Targets the screen can't show (a laptop at 60 cm shows about ±9° vertically); none is
      // shown on a file.
      double reach_h = 0, reach_v = 0;
      const TargetScreen scr = target_screen();
      bool off_screen = false;
      for (const auto& t : on_file ? oi::Json::array() : proc["targets"]) {
        reach_h = std::max(reach_h, std::abs(t[0].get<double>()));
        reach_v = std::max(reach_v, std::abs(t[1].get<double>()));
        if (scr.index >= 0 && !scr.shows(t[0].get<double>(), t[1].get<double>())) off_screen = true;
      }
      // Off the screen: said here, and at the targets' reach in Options, where it's fixed (the PI: "the max
      // eccentricity of the targets. Which then is what should have the warning if they fall outside").
      if ((parts & kCalNotes) && off_screen) ImGui::TextColored(col::vec(col::kWarn), "Some targets are off the screen: see Advanced.");
      auto draw_reach = [&] {
        if (!off_screen) return;
        // Fick angles: a target toward a corner lands higher or lower than one straight above or
        // below (y = d·tan v / cos h), so the corners leave the screen first.
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col::vec(col::kWarn),
                           "Some targets are off the screen: they reach ±%.0f° × ±%.0f°; the screen shows ±%.1f° × ±%.1f° "
                           "across its middle, less toward its corners.",
                           reach_h, reach_v, scr.half_h_deg, scr.half_v_deg);
        ImGui::PopTextWrapPos();
        // A grid's size is its amplitude setting, when the procedure names one: offer the largest
        // that shows every target, scaled as the grid is (to 95 % of it, and whole degrees).
        const std::string amplitude = proc.value("amplitude_setting", "");
        const double reach = std::max(reach_h, reach_v);
        if (!amplitude.empty() && reach > 0) {
          const auto all_show = [&](double a) {
            for (const auto& t : proc["targets"]) {
              if (!scr.shows(t[0].get<double>() * a / reach, t[1].get<double>() * a / reach)) return false;
            }
            return true;
          };
          double lo = 0, hi = reach;
          for (int i = 0; i < 40; ++i) (all_show((lo + hi) / 2) ? lo : hi) = (lo + hi) / 2;
          const double fit = std::floor(lo * 0.95);
          char lab[64];
          std::snprintf(lab, sizeof lab, "Fit to the screen (±%.0f°)", fit);
          if (ui::icon_button("fit", Icon::None, lab, Tone::Neutral, fit >= 1)) set_setting(amplitude, fit);
          if (ImGui::IsItemHovered()) ui::tooltip("Sets the farthest target. Or sit farther: the screen's distance is the rig's.");
        }
      };
      for (const auto& m : (parts & kCalNotes) ? missing : std::vector<std::string>()) {
        ImGui::TextColored(col::vec(col::kWarn), "Needs %s, which nothing in this profile tracks.%s",
                           output_name(m).c_str(), producer_hint(m, 1000).c_str());
      }
      if ((parts & kCalNotes) && !proc.value("ready", true) && proc.contains("needs") &&
          cal_notes_seen_.insert(proc["needs"].get<std::string>()).second) {  // once, though several procedures say it
        ui::caption("%s", proc["needs"].get<std::string>().c_str());
      }
      ImGui::PopTextWrapPos();
      // The procedure's switch, if it has one: a setting; on whatever it says while the model it
      // stands in for is missing (forced).
      const bool has_settings = proc.contains("option") || (n > 1 && !on_file);
      const bool has_result = result.is_object() && result.value("component", "") == pname && result.value("procedure", "") == pid;
      if ((parts & (kCalSettings | kCalResult)) && (has_settings || has_result)) ui::group_header(proc.value("name", pid).c_str());
      if ((parts & kCalSettings) && proc.contains("option")) {
        const oi::Json& o = proc["option"];
        bool on = o.value("on", false);
        const bool forced = o.value("forced", false);
        ImGui::BeginDisabled(forced || active);
        if (ImGui::Checkbox(o.value("label", "").c_str(), &on)) set_setting(o.value("setting", ""), on);
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          const std::string why = forced ? "On: no " + output_name(o.value("model", std::string())) +
                                               " is in effect, so this procedure sets one."
                                         : "Setting " + o.value("setting", std::string()) + ".";
          ui::tooltip("%s", why.c_str());
        }
      }
      if ((parts & kCalSettings) && n > 1 && !on_file) {
        // The targets, the procedure's own: how far out the farthest is (its eccentricity) and how
        // many; which eyes see them (the core's, PLUGINS-SPEC 20.4); then the screen they're shown
        // on, the rig's.
        setting_table("##targets", {{proc.value("amplitude_setting", std::string()), "Farthest target, horizontally"},
                                    {proc.value("aspect_setting", std::string()), "Aspect ratio"},
                                    {proc.value("count_setting", std::string()), "Targets"},
                                    {proc.value("repeats_setting", std::string()), "Passes of the grid"},
                                    {"calibration.target_eyes", "Eyes that see the targets"},
                                    {"calibration.first_settle", "First target, more time"},
                                    {"calibration.background", "Background luminance"},
                                    {"calibration.background_variation", "Vary the background"},
                                    {"calibration.background_min", "Background, darkest"},
                                    {"calibration.background_max", "Background, brightest"},
                                    {"calibration.background_period", "Background, one cycle"},
                                    {"calibration.background_steps", "Background, steps in a cycle"}});
        draw_reach();
        draw_target_screen(scr);
      }
      if ((parts & kCalResult) && result.is_object() && result.value("component", "") == pname && result.value("procedure", "") == pid) {
        const bool ok = result.value("ok", false);
        ImGui::PushTextWrapPos(0);
        // Its models since replaced: said, and dimmed, so it doesn't stand beside what's in effect.
        const oi::Json replaced = result.value("replaced", oi::Json());
        const ImU32 tone = !ok ? col::kWarn : replaced.is_object() ? col::kTextDim : col::kGood;
        // The headline is the estimate (PLUGINS-SPEC 8.8.6): what the calibration does on frames it was not fitted on; the fit's own
        // error, on its targets, is what the message says, beside it. Not estimated: the reason, in the estimate's place.
        const oi::Json estimate = result.value("estimate", oi::Json());
        const bool estimated = ok && estimate.is_object() && estimate.value("estimated", false);
        ImGui::TextColored(col::vec(tone), "%s%s: %s", ok ? "Done" : "Not fitted",
                           result.contains("time") ? (" " + result.value("time", "")).c_str() : "",
                           estimated ? estimate.value("summary", "").c_str() : result.value("message", "").c_str());
        if (estimated) {
          ui::caption("On its own targets: %s", result.value("message", "").c_str());
        } else if (ok && estimate.is_object()) {
          ui::caption("Not estimated: %s", estimate.value("why", "").c_str());
        }
        if (replaced.is_object()) {
          const oi::Json by = replaced.value("by", oi::Json());
          const std::string what = by.is_string() ? fs::path(by.get<std::string>()).filename().string() : std::string();
          ImGui::TextColored(col::vec(col::kWarn), "No longer in effect: %s.",
                             what.empty() ? "its models were cleared" : ("replaced by " + what).c_str());
        }
        ImGui::PopTextWrapPos();
      }
      ImGui::PopID();
    }
  }

  /// While the eye is placed by hand (UI-SPEC 12), its three buttons on the tabs' row in place of the progress: Apply, Another frame, Cancel.
  void draw_placing_actions(const oi::Json& status) {
    const float y = ImGui::GetCursorPosY();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("Placing by hand on frame %llu", static_cast<unsigned long long>(status.value("frame", std::uint64_t{0})));
    ImGui::SameLine(0, 16);
    ImGui::SetCursorPosY(y);
    if (ui::icon_button("apply", Icon::None, "Apply", Tone::Primary, !placing_.eyes.empty(), 0, 110)) {
      run("calibration.place", {{"placed", placed_json()}});
    }
    if (ImGui::IsItemHovered()) ui::tooltip("Makes the eye model from what's placed. A placement that doesn't fit is refused, the frame kept.");
    ImGui::SameLine(0, 8);
    ImGui::SetCursorPosY(y);
    if (ui::icon_button("again", Icon::None, "Another frame", Tone::Neutral, true, 0, 130)) {
      if (run("calibration.stop")) run("calibration.start", {{"component", placing_.component}, {"procedure", placing_.procedure}});
    }
    if (ImGui::IsItemHovered()) ui::tooltip("Holds the frame shown now instead (pause a file where you want it first).");
    ImGui::SameLine(0, 8);
    ImGui::SetCursorPosY(y);
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Neutral, true, 0, 110)) run("calibration.stop");
  }

  /// The tab's actions on the tabs' row: each procedure that shows targets is a button (Start calibration, the one target), an arrow
  /// opens the others (Other ways); while one runs, its progress and Stop.
  void draw_calibrate_actions() {
    const CalCtx cx = calibrate_ctx();
    if (cx.list["calibrations"].empty()) {
      ImGui::AlignTextToFramePadding();
      ui::caption("No calibrations in this profile: add one in Settings · Processing.");
      return;
    }
    if (cx.active && cx.status.value("by_hand", false)) {
      draw_placing_actions(cx.status);
      return;
    }
    if (cx.active) {
      for (const auto& p : cx.list["calibrations"]) {
        for (const auto& proc : p["procedures"]) {
          if (cx.status.value("component", "") == p.value("name", "") && cx.status.value("procedure", "") == proc.value("id", "")) {
            draw_procedure(cx, p, proc, kCalButton);
            draw_calibration_name(cx, p);
          }
        }
      }
      return;
    }
    bool first = true, others = false;
    const float y = ImGui::GetCursorPosY();  // the buttons on one line
    for (const auto& p : cx.list["calibrations"]) {
      bool drew = false;
      for (const auto& proc : p["procedures"]) {
        if (proc["targets"].empty()) {  // no targets shown to the subject: by hand, from eye movements, a reference tracker
          others = true;
          continue;
        }
        if (!first) {
          ImGui::SameLine(0, 8);
          ImGui::SetCursorPosY(y);
        }
        first = false;
        draw_procedure(cx, p, proc, kCalButton);
        drew = true;
      }
      if (drew) draw_calibration_name(cx, p);
    }
    if (!others) return;
    ImGui::SameLine(0, 8);
    ImGui::SetCursorPosY(y);
    // The other ways open toward the right, beside the arrow, and close again.
    if (ui::icon_button("otherways", other_ways_open_ ? Icon::Left : Icon::Right, other_ways_open_ ? "" : "Other ways", Tone::Ghost)) {
      other_ways_open_ = !other_ways_open_;
    }
    if (ImGui::IsItemHovered()) {
      ui::tooltip("The procedures with no targets to show: placing the eye by hand, from the eyes' own movements, on a reference tracker.");
    }
    if (!other_ways_open_) return;
    for (const auto& p : cx.list["calibrations"]) {
      bool drew = false;
      for (const auto& proc : p["procedures"]) {
        if (!proc["targets"].empty()) continue;
        ImGui::SameLine(0, 8);
        ImGui::SetCursorPosY(y);
        draw_procedure(cx, p, proc, kCalButton);
        drew = true;
      }
      if (drew) draw_calibration_name(cx, p);
    }
  }

  /// A file the steps in use can't use (PLUGINS-SPEC 8.7): change to its steps, or not at all. Drawn with the tab, open or not the drawer.
  void draw_calibration_steps_popup() {
    if (open_calibration_steps_) {
      ImGui::OpenPopup("Can't use it##calibration_steps");
      open_calibration_steps_ = false;
    }
    if (ImGui::BeginPopupModal("Can't use it##calibration_steps", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
      const std::string file = calibration_check_.value("file", "");
      ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32);
      ImGui::TextUnformatted((fs::path(file).filename().string() + " can't be used by the steps in use:").c_str());
      for (const auto& d : calibration_check_.value("problems", oi::Json::array())) ImGui::BulletText("%s", d.get<std::string>().c_str());
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      const bool can_change = can("pipeline.set");
      if (ui::icon_button("use", Icon::None, "Use its steps", Tone::Primary, can_change)) {
        load_calibration_file(file, "use");
        ImGui::CloseCurrentPopup();
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip(can_change ? "Change the pipeline and the calibration to the ones it was made with, then load it."
                               : "Stop tracking first: the steps change only while stopped.");
      }
      ImGui::SameLine();
      if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Neutral, true)) ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
  }

  /// The main area: what the procedures say (what is wrong, the last result), then the eyes on the left as Monitor shows them with
  /// what the calibration fits on under them, and the gaze on the screen's targets beside them; or what replaces them while a
  /// procedure places the eye by hand, refines, or has fixations to type targets for.
  void draw_calibrate_main(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    const CalCtx cx = calibrate_ctx();
    const oi::Json& list = cx.list;
    const oi::Json& status = cx.status;
    // The cameras (PLUGINS-SPEC 8.14 (d), D573): a notice while one isn't calibrated, a line when only the iris knows them.
    draw_cameras_notice(list);
    draw_calibration_steps_popup();
    if (cx.active && status.value("by_hand", false)) {
      draw_placing(status, frames, sample);  // placed by hand: the eyes, large, in place of the gaze
      return;
    }
    if (cx.active && status.value("refines", false)) {
      draw_refining(status);  // from eye movements: the eyes as the model so far places them, and how it stands
      return;
    }
    if (cx.active && status.value("fixations", false) && status.value("phase", "") == "typing") {
      draw_fixations(status);  // on a file's fixations: what was found, and the targets to type in
      return;
    }
    refresh_gaze_points(status);
    const bool pupils = pupils_shown(status);
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 16;
    const float left_w = thumbs_width(avail.x);
    ImGui::BeginChild("##calleft", ImVec2(left_w, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    const float top_y = ImGui::GetCursorPosY();
    draw_camera_thumbs(frames, sample, left_w, pupils ? std::max(120.0f, avail.y * 0.45f) : 0.0f);
    if (pupils) {
      const float used = ImGui::GetCursorPosY() - top_y;
      const float room = std::max(120.0f, avail.y - used - 4);
      const ImVec2 at = ImGui::GetCursorScreenPos();
      draw_raw_pupils(status, at, left_w, room);
      ImGui::Dummy(ImVec2(left_w, room));
    }
    ImGui::EndChild();
    ImGui::SameLine(0, gap);
    ImGui::BeginChild("##calright", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    draw_gaze_field(list, status);
    ImGui::EndChild();
  }

  /// The Advanced drawer: every setting of the procedures (where the targets are, how many, which eyes see them, the background, the
  /// switches), the gaze overlay, and the models in effect with how good each is.
  void draw_calibrate_advanced() {
    const CalCtx cx = calibrate_ctx();
    const oi::Json& list = cx.list;
    const bool active = cx.active;
    const oi::Json& status = cx.status;
    (void)status;
    ImGui::PushTextWrapPos(0);
    const bool on_file = cx.on_file;
    if (on_file) {
      ImGui::PushTextWrapPos(0);
      ui::caption("On a video or recording no target is shown: one target takes the next frame as the subject looking at "
                  "the center; procedures with more targets run on the subject's fixations, in a stretch of the file from "
                  "the frame shown, each target's angles typed in.");
      bool taught = false;
      for (const auto& p : list["calibrations"]) {
        for (const auto& proc : p["procedures"]) taught = taught || proc.contains("reference");
      }
      if (taught) {
        ui::caption("Calibrate on the reference tracker runs on it: the whole file once, as fast as possible, the "
                    "reference tracker's gaze (an OMLab Mobile recording's ARKit) as every frame's target.");
      }
      bool placed = false;
      for (const auto& p : list["calibrations"]) {
        for (const auto& proc : p["procedures"]) placed = placed || proc.value("by_hand", false);
      }
      if (placed) ui::caption("Calibrate by hand runs on it too: on the frame shown, with no targets.");
      if (stats_.playback == oi::kRecordingSource) ui::caption("The recording's calibration is in effect, as it was recorded.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
    }
    ImGui::PopTextWrapPos();
    cal_notes_seen_.clear();
    for (const auto& p : list["calibrations"]) {
      for (const auto& proc : p["procedures"]) draw_procedure(cx, p, proc, kCalSettings | kCalNotes | kCalResult);
    }
    ui::group_header("Gaze");
    // The same on the calibration screen itself, over everything there (draw_gaze_overlay).
    ImGui::Checkbox("Show the gaze on the calibration screen", &gaze_overlay_);
    if (ImGui::IsItemHovered()) {
      ui::tooltip("A dot where each eye looks, in the gaze display's colors, over everything on the screen the targets are "
                  "shown on; clicks go through it. Hidden while a procedure shows its targets.");
    }
    ui::group_header("Models in effect");
    if (list["models"].empty()) {
      ImGui::PushTextWrapPos(0);
      if (stats_.playback == oi::kRecordingSource) {
        ui::caption("None: the recording has no calibration, or none yet at this point of it.");
      } else {
        ui::caption("None yet. Calibrated data (gaze in degrees, the head relative to rest) appears once a procedure has fitted its model.");
      }
      ImGui::PopTextWrapPos();
    }
    for (const auto& m : list["models"]) {
      const std::string id = m.value("id", "");
      ImGui::PushID(id.c_str());
      const std::string source = m.value("source", "");
      ui::dot_text(source == "fitted" || source == "by hand" ? col::kGood : col::kTextDim, "%s", output_name(id).c_str());
      ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - ui::reset_button_width());
      if (ui::reset_button("reset", true, "Forget this model: its calibrated data stops until it's fitted again.")) {
        run("models.reset", {{"id", id}});
      }
      const std::string q = quality_text(m.value("quality", oi::Json::object()));
      ui::caption("%s %s · %s%s%s", m.value("source", "").c_str(), m.value("time", "").c_str(), m.value("by", "").c_str(),
                  q.empty() ? "" : " · ", q.c_str());
      if (m.contains("run")) {
        const std::string run = m.value("run", "");
        ui::caption("From the run %s", run.c_str());
        if (ImGui::IsItemHovered()) ui::tooltip("%s", run.c_str());
      }
      if (id == oi::out::HeadModel::kId) draw_head_model_lines(m);
      draw_estimate(m);
      if (id == oi::out::EyeModel::kId) draw_second_stage(m);
      ImGui::PopID();
    }
    // The calibration in effect is one record (PLUGINS-SPEC 8.7): its models, the runs behind them with
    // the frames they were fitted on, and the steps. Kept in memory; Save writes it, Load puts one back.
    ImGui::Spacing();
    if (ui::icon_button("loadcal", Icon::None, "Load a calibration…", Tone::Neutral, can("calibration.load") && !active)) {
      ImGui::OpenPopup("##load_calibration");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Puts a saved calibration back in effect: its models and the runs behind them. Its iris width comes "
                  "back with it, locked. A recording keeps its own, in its folder (<name>_calibration.json).");
    }
    ImGui::SameLine();
    if (ui::icon_button("savecal", Icon::None, "Save the calibration…", Tone::Neutral,
                        can("calibration.save") && !list["models"].empty())) {
      if (calibration_path_[0] == 0) {
        std::snprintf(calibration_path_, sizeof calibration_path_, "%s", (fs::path(data_folder()) / "calibration.json").string().c_str());
      }
      ImGui::OpenPopup("##save_calibration");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(list["models"].empty() ? "Nothing is calibrated."
                                         : "Writes the models in effect, the runs behind them with their frames, and the "
                                           "steps to a file: Load a calibration… puts it back, and a profile can name it.");
    }
    ImGui::SameLine();
    if (ui::icon_button("clearcal", Icon::None, "Clear the calibration", Tone::Neutral,
                        can("models.reset") && !list["models"].empty() && !active)) {
      run("models.reset");
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(list["models"].empty() ? "Nothing is calibrated."
                                         : "Forgets every model in effect at once, as each one's reset arrow does: the "
                                           "calibrated data stops, and the iris width unlocks, and the runs behind them "
                                           "go. Save the calibration… first to keep it.");
    }
    if (ImGui::BeginPopup("##load_calibration")) {
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 28 - browse_width());
      ImGui::InputTextWithHint("##calfile", paths_here() ? "a calibration file" : "a calibration file on the engine's computer",
                               calibration_path_, sizeof calibration_path_);
      // The dialog starts in the data folder, or near the path typed.
      const std::string near = calibration_path_[0] != 0 ? std::string(calibration_path_)
                                                          : (fs::path(data_folder()) / "calibration.json").string();
      if (const std::string chosen = browse_button("browsecal", false, near, {"json"}); !chosen.empty()) {
        std::snprintf(calibration_path_, sizeof calibration_path_, "%s", chosen.c_str());
      }
      ImGui::SameLine();
      if (ui::icon_button("load", Icon::None, "Load", Tone::Primary, calibration_path_[0] != 0)) {
        request_calibration_load(calibration_path_);
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("##save_calibration")) {
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 28 - browse_width());
      ImGui::InputTextWithHint("##calsavefile", paths_here() ? "where to save it" : "where to save it, on the engine's computer",
                               calibration_path_, sizeof calibration_path_);
      if (const std::string chosen = browse_button("browsesave", false, calibration_path_, {"json"}, true, true); !chosen.empty()) {
        std::snprintf(calibration_path_, sizeof calibration_path_, "%s", chosen.c_str());
      }
      ImGui::SameLine();
      if (ui::icon_button("save", Icon::None, "Save", Tone::Primary, calibration_path_[0] != 0)) {
        try {
          const oi::Json r = client_->call("calibration.save", {{"file", std::string(calibration_path_)}});
          notify("Saved " + std::to_string(r.value("models", oi::Json::array()).size()) + " models and " +
                 std::to_string(r.value("runs", oi::Json::array()).size()) + " runs to " + fs::path(calibration_path_).filename().string());
        } catch (const std::exception& e) {
          notify(e.what(), true);
        }
        ImGui::CloseCurrentPopup();
      }
      ImGui::EndPopup();
    }
  }

  // ---- N targets on a file's fixations (PLUGINS-SPEC 8.8.3, UI-SPEC 12) ----

  // What was found in a stretch of the file (calibration.fixations), and what's typed in for each
  // cluster: its target, or discarded.
  struct FixationEdit {
    char h[16] = "";
    char v[16] = "";
    bool keep = true;
    /// The target typed in, when both numbers read.
    [[nodiscard]] bool target(double& th, double& tv) const {
      char* end = nullptr;
      th = std::strtod(h, &end);
      if (end == h) return false;
      tv = std::strtod(v, &end);
      return end != v && std::isfinite(th) && std::isfinite(tv);
    }
  };
  struct FixationsUi {
    int version = -1;
    oi::Json found;                   // calibration.fixations
    std::vector<FixationEdit> edits;  // one per cluster
    std::int64_t from = 0, to = 0;    // the stretch being edited
    float spread = 1.0f, radius = 2.0f;
    std::string error;
    int lit = -1;      // the cluster pointed at last frame: drawn lit
    int hovered = -1;  // ... this frame, in the table, the field or the trace
    int resuggest_at = -1;  // the frame to suggest again at (the grid's amplitude changed: once it's set)
  };

  /// A cluster's color, the golden angle from the one before; a discarded one's is faint.
  static ImU32 cluster_color(int k, bool keep) {
    if (!keep) return col::kTextFaint;
    float r = 0, g = 0, b = 0;
    ImGui::ColorConvertHSVtoRGB(std::fmod(0.13f + 0.618034f * static_cast<float>(k), 1.0f), 0.55f, 0.95f, r, g, b);
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, 1.0f));
  }

  /// What calibration.fixations gave: the edits start from the targets suggested.
  void take_fixations(oi::Json found) {
    FixationsUi& fx = fixations_;
    fx.found = std::move(found);
    const oi::Json& f = fx.found;
    fx.version = f.value("version", -1);
    fx.edits.clear();
    for (const auto& c : f.value("clusters", oi::Json::array())) {
      FixationEdit e;
      if (c["target"].is_array()) {
        std::snprintf(e.h, sizeof e.h, "%g", c["target"][0].get<double>());
        std::snprintf(e.v, sizeof e.v, "%g", c["target"][1].get<double>());
      }
      e.keep = c.value("keep", true);
      fx.edits.push_back(e);
    }
    fx.from = f["window"][0].get<std::int64_t>();
    fx.to = f["window"][1].get<std::int64_t>();
    fx.spread = f["settings"].value("spread", 1.0f);
    fx.radius = f["settings"].value("radius", 2.0f);
    fx.hovered = fx.lit = -1;
  }

  /// Fetches what was found, once each time it's found (again).
  void fetch_fixations(const oi::Json& status) {
    const int version = status.value("version", -1);
    if (version == fixations_.version) return;
    try {
      take_fixations(client_->call("calibration.fixations"));
      fixations_.error.clear();
    } catch (const std::exception& e) {
      fixations_.found = oi::Json();
      fixations_.version = version;  // not again every frame
      fixations_.error = e.what();
    }
  }

  /// Finds them again, in what was collected, with the stretch and settings edited (and the grid as
  /// it is now, for the suggestions).
  void find_fixations_again() {
    FixationsUi& fx = fixations_;
    try {
      take_fixations(client_->call("calibration.fixations", {{"window", {fx.from, fx.to}},
                                                              {"spread", fx.spread},
                                                              {"radius", fx.radius}}));
      fx.error.clear();
    } catch (const std::exception& e) {
      fx.error = e.what();
    }
  }

  void draw_fixations(const oi::Json& status) {
    fetch_fixations(status);
    FixationsUi& fx = fixations_;
    fx.lit = fx.hovered;
    fx.hovered = -1;
    if (fx.resuggest_at >= 0 && ImGui::GetFrameCount() >= fx.resuggest_at) {
      fx.resuggest_at = -1;
      find_fixations_again();
    }
    ui::begin_card("fixations", ImGui::GetContentRegionAvail().y);
    ui::card_title((status.value("name", std::string("Calibrate")) + ", on the subject's fixations").c_str());
    ImGui::PushTextWrapPos(0);
    if (!fx.error.empty()) ImGui::TextColored(col::vec(col::kWarn), "%s", fx.error.c_str());
    const oi::Json& f = fx.found;
    if (!f.is_object()) {
      ImGui::PopTextWrapPos();
      if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Neutral, true, 0, 90)) run("calibration.stop");
      ui::end_card();
      return;
    }
    const oi::Json clusters = f.value("clusters", oi::Json::array());
    const std::size_t frames = f.value("frames", std::size_t{0}), with = f.value("gaze_frames", std::size_t{0});
    const bool from_pupil = f.value("gaze_from", "") == "pupil";
    const double seconds = f["seconds"].is_number() ? f["seconds"].get<double>() : 0.0;
    ui::caption("Frames %lld to %lld of the file (%.1f s): %zu fixations, in %zu clusters, one per target in the order "
                "first looked at. Found in %s.",
                static_cast<long long>(f["window"][0].get<std::int64_t>()), static_cast<long long>(f["window"][1].get<std::int64_t>()),
                seconds, f.value("fixations", std::size_t{0}), clusters.size(),
                from_pupil ? "each eye's pupil through an average eye (nothing is calibrated yet): rough degrees, their zero "
                             "where the eyes were most of the stretch"
                           : "the calibration's gaze");
    if (frames > 0 && with * 2 < frames) {
      ImGui::TextColored(col::vec(col::kWarn), "Gaze on %zu of %zu frames only: the eyes weren't found on the others.", with, frames);
    }
    if (clusters.empty()) {
      ImGui::TextColored(col::vec(col::kWarn), "No fixations here: choose frames where the subject looks at the targets, or "
                                               "let a fixation's frames stray further.");
    }
    ImGui::PopTextWrapPos();

    // The stretch, and how fixations are found: found again in what was run through, or run again.
    {
      const std::int64_t lo = 0, hi = std::max<std::int64_t>(0, stats_.frame_count - 1);
      const float w = ImGui::GetFontSize() * 4.6f;
      const oi::Json& asked = f["asked"];
      const oi::Json& collected = f["collected"];
      const oi::Json& st = f["settings"];
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("Frames");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(w);
      ImGui::DragScalar("##from", ImGuiDataType_S64, &fx.from, 1.0f, &lo, &hi, "%lld", ImGuiSliderFlags_AlwaysClamp);
      ImGui::SameLine();
      ImGui::TextUnformatted("to");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(w);
      ImGui::DragScalar("##to", ImGuiDataType_S64, &fx.to, 1.0f, &fx.from, &hi, "%lld", ImGuiSliderFlags_AlwaysClamp);
      const bool inside = fx.from >= asked[0].get<std::int64_t>() &&
                          fx.to <= std::max(asked[1].get<std::int64_t>(), collected[1].get<std::int64_t>());
      const bool edited = fx.from != f["window"][0].get<std::int64_t>() || fx.to != f["window"][1].get<std::int64_t>() ||
                          std::abs(fx.spread - st.value("spread", 1.0f)) > 1e-3f || std::abs(fx.radius - st.value("radius", 2.0f)) > 1e-3f;
      ImGui::SameLine(0, 12);
      if (inside) {
        if (ui::icon_button("refind", Icon::None, "Find again", edited ? Tone::Primary : Tone::Neutral, edited)) find_fixations_again();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ui::tooltip("In these frames, as they were run through, with the settings below: the targets typed in start "
                      "again from the suggestions.");
        }
      } else {
        if (ui::icon_button("rerun", Icon::None, "Run again on these frames", Tone::Primary, true)) {
          const oi::Json again = {{"component", status.value("component", "")}, {"procedure", status.value("procedure", "")},
                                  {"window", {fx.from, fx.to}}};
          if (run("calibration.stop")) run("calibration.start", again);
        }
        if (ImGui::IsItemHovered()) {
          ui::tooltip("These frames weren't run through (frames %lld to %lld were): runs them as fast as possible, a "
                      "minute's worth at most.",
                      static_cast<long long>(collected[0].get<std::int64_t>()), static_cast<long long>(collected[1].get<std::int64_t>()));
        }
      }
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("A fixation within");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(w * 0.8f);
      ImGui::DragFloat("##spread", &fx.spread, 0.02f, 0.2f, 5.0f, "%.1f°", ImGuiSliderFlags_AlwaysClamp);
      if (ImGui::IsItemHovered()) {
        ui::tooltip("How far a fixation's frames may be from its center: more than this, the gaze has moved on. Widened to "
                    "the gaze's noise when it's noisier: %.1f° here.",
                    f["spread"].is_number() ? f["spread"].get<double>() : 0.0);
      }
      ImGui::SameLine(0, 12);
      ImGui::TextUnformatted("one target within");
      ImGui::SameLine();
      ImGui::SetNextItemWidth(w * 0.8f);
      ImGui::DragFloat("##radius", &fx.radius, 0.05f, 0.3f, 15.0f, "%.1f°", ImGuiSliderFlags_AlwaysClamp);
      if (ImGui::IsItemHovered()) ui::tooltip("Fixations whose centers are this close are on one target.");
    }
    ImGui::Spacing();
    draw_fixation_trace(f, std::clamp(ImGui::GetContentRegionAvail().y * 0.28f, 110.0f, 190.0f));
    ImGui::Spacing();

    // The clusters where the gaze was, and the table to type each one's target in.
    const float buttons_h = ImGui::GetFrameHeightWithSpacing() * 2.6f;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float body_h = std::max(120.0f, avail.y - buttons_h);
    const float field_w = std::min(avail.x * 0.37f, body_h);
    ImGui::BeginChild("##fixfield", ImVec2(field_w, body_h));
    draw_fixation_field(f, field_w);
    ImGui::EndChild();
    ImGui::SameLine(0, 12);
    ImGui::BeginChild("##fixtable", ImVec2(0, body_h));
    draw_fixation_table(f);
    ImGui::EndChild();

    // Suggest, fit, cancel.
    std::vector<int> untyped;
    int kept = 0;
    for (std::size_t k = 0; k < fx.edits.size(); ++k) {
      double h = 0, v = 0;
      if (!fx.edits[k].keep) continue;
      ++kept;
      if (!fx.edits[k].target(h, v)) untyped.push_back(static_cast<int>(k) + 1);
    }
    double amplitude = 0;
    for (const auto& t : f.value("targets", oi::Json::array())) {
      amplitude = std::max({amplitude, std::abs(t[0].get<double>()), std::abs(t[1].get<double>())});
    }
    ImGui::PushTextWrapPos(0);
    const double scale = f["scale"].is_number() ? f["scale"].get<double>() : 1.0;
    if (scale < 0.75 || scale > 1.33) {
      ImGui::TextColored(col::vec(col::kWarn),
                         "The fixations spread %.1f times as far as the grid's targets (±%.0f°): were the targets elsewhere? "
                         "Type them in, or set the grid's amplitude and suggest again.%s",
                         scale, amplitude, from_pupil ? " (An average eye's gain is rough too.)" : "");
    }
    if (!untyped.empty()) {
      std::string list;
      for (int k : untyped) list += (list.empty() ? "" : ", ") + std::to_string(k);
      ImGui::TextColored(col::vec(col::kWarn), "Type in the target of %s %s, or discard %s.",
                         untyped.size() == 1 ? "cluster" : "clusters", list.c_str(), untyped.size() == 1 ? "it" : "them");
    }
    ImGui::PopTextWrapPos();
    const bool can_fit = kept > 0 && untyped.empty();
    if (ui::icon_button("fit", Icon::None, "Fit", Tone::Primary, can_fit, 0, 90)) {
      oi::Json targets = oi::Json::array();
      for (const auto& e : fx.edits) {
        double h = 0, v = 0;
        targets.push_back(e.keep && e.target(h, v) ? oi::Json::array({h, v}) : oi::Json());
      }
      try {
        client_->call("calibration.place", {{"placed", {{"targets", targets}, {"version", fx.version}}}});
        fx.error.clear();
      } catch (const std::exception& e) {
        fx.error = e.what();  // refused: the fixations are kept, to correct
      }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("Fits as the grid does live, each kept cluster's frames at the target typed in for it.");
    }
    ImGui::SameLine();
    // The grid's amplitude, when the procedure has one (what the suggestions are).
    std::string amplitude_path;
    const oi::Json list = calibration_list();
    for (const auto& p : list["calibrations"]) {
      if (p.value("name", "") != status.value("component", "")) continue;
      for (const auto& proc : p["procedures"]) {
        if (proc.value("id", "") == status.value("procedure", "")) amplitude_path = proc.value("amplitude_setting", "");
      }
    }
    char suggest[64];
    std::snprintf(suggest, sizeof suggest, amplitude_path.empty() ? "Suggest from the grid (±%.0f°)" : "Suggest from the grid", amplitude);
    if (ui::icon_button("suggest", Icon::None, suggest, Tone::Neutral, !f.value("targets", oi::Json::array()).empty())) {
      find_fixations_again();
    }
    if (ImGui::IsItemHovered()) {
      ui::tooltip("Each cluster's target from the grid's (the procedure's targets), the clusters moved and scaled together "
                  "onto them: undoes what's typed. Set the grid's amplitude first when the subject's targets were further "
                  "out or nearer.");
    }
    if (!amplitude_path.empty()) {
      float a = static_cast<float>(number(amplitude_path));
      ImGui::SameLine(0, 6);
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted("at");
      ImGui::SameLine(0, 6);
      ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.0f);
      if (ImGui::DragFloat("##amplitude", &a, 0.1f, 1.0f, 45.0f, "±%.0f°", ImGuiSliderFlags_AlwaysClamp)) {
        set_setting(amplitude_path, static_cast<double>(a));
      }
      if (ImGui::IsItemDeactivatedAfterEdit()) fx.resuggest_at = ImGui::GetFrameCount() + 3;
      if (ImGui::IsItemHovered()) ui::tooltip("The grid's amplitude (its setting): the suggestions follow it.");
    }
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Neutral, true, 0, 90)) run("calibration.stop");
    ui::end_card();
  }

  /// The stretch's gaze over time, horizontal and vertical, each cluster's fixations shaded in its
  /// color with its number.
  void draw_fixation_trace(const oi::Json& f, float height) {
    FixationsUi& fx = fixations_;
    const oi::Json& tr = f["trace"];
    auto column = [](const oi::Json& a) {
      std::vector<double> out;
      out.reserve(a.size());
      for (const auto& x : a) out.push_back(x.is_number() ? x.get<double>() : NAN);
      return out;
    };
    const std::vector<double> t = column(tr["t"]), h = column(tr["h"]), v = column(tr["v"]);
    const int n = static_cast<int>(std::min({t.size(), h.size(), v.size()}));
    if (!ImPlot::BeginPlot("##fixtrace", ImVec2(-1, height), ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect)) return;
    ImPlot::SetupAxes("seconds", "deg", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
    ImPlot::SetupLegend(ImPlotLocation_North, ImPlotLegendFlags_Horizontal | ImPlotLegendFlags_Outside);
    const oi::Json clusters = f.value("clusters", oi::Json::array());
    ImDrawList* dl = ImPlot::GetPlotDrawList();
    const ImVec2 pp = ImPlot::GetPlotPos();
    const ImVec2 ps = ImPlot::GetPlotSize();
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool inside = ImPlot::IsPlotHovered();
    ImPlot::PushPlotClipRect();
    for (std::size_t k = 0; k < clusters.size(); ++k) {
      const bool keep = k < fx.edits.size() ? fx.edits[k].keep : true;
      const ImU32 c = cluster_color(static_cast<int>(k), keep);
      const bool lit = fx.lit == static_cast<int>(k);
      for (const auto& span : clusters[k]["fixations"]) {
        if (!span[0].is_number() || !span[1].is_number()) continue;
        const float x0 = ImPlot::PlotToPixels(span[0].get<double>(), 0).x;
        const float x1 = std::max(x0 + 1.0f, ImPlot::PlotToPixels(span[1].get<double>(), 0).x);
        dl->AddRectFilled(ImVec2(x0, pp.y), ImVec2(x1, pp.y + ps.y), col::alpha(c, lit ? 90 : 45));
        const std::string label = std::to_string(k + 1);
        dl->AddText(ImVec2(x0 + 3, pp.y + 2), c, label.c_str());
        if (inside && mouse.x >= x0 && mouse.x <= x1) fx.hovered = static_cast<int>(k);
      }
    }
    ImPlot::PopPlotClipRect();
    ImPlot::SetNextLineStyle(col::vec(col::kBoth));
    ImPlot::PlotLine("horizontal", t.data(), h.data(), n);
    ImPlot::SetNextLineStyle(col::vec(col::kTextDim));
    ImPlot::PlotLine("vertical", t.data(), v.data(), n);
    ImPlot::EndPlot();
  }

  /// Where the gaze was: each frame faint in its cluster's color, each cluster a disk (larger, held
  /// longer) with its number and the target typed in for it.
  void draw_fixation_field(const oi::Json& f, float side) {
    FixationsUi& fx = fixations_;
    const oi::Json clusters = f.value("clusters", oi::Json::array());
    const oi::Json& tr = f["trace"];
    double extent = 5;
    for (const auto& c : clusters) {
      if (c["h"].is_number()) extent = std::max({extent, std::abs(c["h"].get<double>()), std::abs(c["v"].get<double>())});
    }
    extent *= 1.3;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 c0(p0.x + side * 0.5f, p0.y + side * 0.5f);
    const float scale = side * 0.5f / static_cast<float>(extent);
    auto at = [&](double h, double v) { return ImVec2(c0.x + static_cast<float>(h) * scale, c0.y - static_cast<float>(v) * scale); };
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p0, ImVec2(p0.x + side, p0.y + side), col::kField, 6);
    dl->PushClipRect(p0, ImVec2(p0.x + side, p0.y + side), true);
    for (double g = -std::floor(extent / 5) * 5; g <= extent; g += 5) {
      const ImU32 gc = g == 0 ? col::kTextFaint : col::kBorder;
      dl->AddLine(at(g, -extent), at(g, extent), gc);
      dl->AddLine(at(-extent, g), at(extent, g), gc);
    }
    const oi::Json& th = tr["h"];
    const oi::Json& tv = tr["v"];
    const oi::Json& tc = tr["cluster"];
    for (std::size_t i = 0; i < th.size() && i < tv.size() && i < tc.size(); ++i) {
      if (!th[i].is_number() || !tv[i].is_number()) continue;
      const int k = tc[i].get<int>();
      const bool keep = k >= 0 && static_cast<std::size_t>(k) < fx.edits.size() ? fx.edits[static_cast<std::size_t>(k)].keep : false;
      dl->AddCircleFilled(at(th[i].get<double>(), tv[i].get<double>()), 1.5f, col::alpha(k < 0 ? col::kTextFaint : cluster_color(k, keep), 90));
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool over = ImGui::IsWindowHovered();
    for (std::size_t k = 0; k < clusters.size(); ++k) {
      const auto& c = clusters[k];
      if (!c["h"].is_number()) continue;
      const bool keep = k < fx.edits.size() ? fx.edits[k].keep : true;
      const ImU32 color = cluster_color(static_cast<int>(k), keep);
      const ImVec2 q = at(c["h"].get<double>(), c["v"].get<double>());
      const float r = 7.0f + 3.0f * static_cast<float>(std::sqrt(std::max(0.0, c.value("seconds", 0.0))));
      if (over && std::hypot(mouse.x - q.x, mouse.y - q.y) <= r) fx.hovered = static_cast<int>(k);
      dl->AddCircleFilled(q, r, col::alpha(color, keep ? 200 : 90));
      if (fx.lit == static_cast<int>(k)) dl->AddCircle(q, r + 4, col::kText, 0, 1.5f);
      const std::string num = std::to_string(k + 1);
      const ImVec2 ts = ImGui::CalcTextSize(num.c_str());
      dl->AddText(ImVec2(q.x - ts.x * 0.5f, q.y - ts.y * 0.5f), col::kOnAccent, num.c_str());
      // The target typed in for it, under it.
      char lab[48];
      double h = 0, v = 0;
      if (!keep) {
        std::snprintf(lab, sizeof lab, "discarded");
      } else if (k < fx.edits.size() && fx.edits[k].target(h, v)) {
        std::snprintf(lab, sizeof lab, "%+g, %+g", h, v);
      } else {
        std::snprintf(lab, sizeof lab, "?");
      }
      const ImVec2 ls = ImGui::CalcTextSize(lab);
      dl->AddText(ui::fonts().small, ui::fonts().small->FontSize * ImGui::GetIO().FontGlobalScale,
                  ImVec2(q.x - ls.x * 0.4f, q.y + r + 2), keep ? col::kText : col::kTextFaint, lab);
    }
    dl->PopClipRect();
    ImGui::Dummy(ImVec2(side, side));
  }

  /// Each cluster: kept or not, where the gaze was, how long, and the target typed in.
  void draw_fixation_table(const oi::Json& f) {
    FixationsUi& fx = fixations_;
    const oi::Json clusters = f.value("clusters", oi::Json::array());
    const ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit |
                                  ImGuiTableFlags_BordersInnerH;
    if (!ImGui::BeginTable("##fixclusters", 6, flags, ImVec2(0, 0))) return;
    ImGui::TableSetupScrollFreeze(0, 1);
    const float number_w = ImGui::GetFontSize() * 3.4f;
    ImGui::TableSetupColumn("Keep");
    ImGui::TableSetupColumn("#");
    ImGui::TableSetupColumn("Gaze was°", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Held");
    ImGui::TableSetupColumn("Target h°", ImGuiTableColumnFlags_WidthFixed, number_w);
    ImGui::TableSetupColumn("v°", ImGuiTableColumnFlags_WidthFixed, number_w);
    ImGui::TableHeadersRow();
    int hovered = -1;
    for (std::size_t k = 0; k < clusters.size() && k < fx.edits.size(); ++k) {
      const auto& c = clusters[k];
      FixationEdit& e = fx.edits[k];
      ImGui::PushID(static_cast<int>(k));
      ImGui::TableNextRow();
      if (fx.lit == static_cast<int>(k)) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, col::alpha(col::kAccent, 40));
      ImGui::TableNextColumn();
      ImGui::Checkbox("##keep", &e.keep);
      if (ImGui::IsItemHovered()) {
        hovered = static_cast<int>(k);
        ui::tooltip(e.keep ? "Kept: fitted at its target. Untick to discard it (not a target: a glance, a blink)."
                           : "Discarded: not fitted.");
      }
      ImGui::TableNextColumn();
      ui::dot_text(cluster_color(static_cast<int>(k), e.keep), "%zu", k + 1);
      if (ImGui::IsItemHovered()) hovered = static_cast<int>(k);
      ImGui::TableNextColumn();
      if (c["h"].is_number()) {
        // Rounded, and never "-0.0".
        auto tenth = [](double x) { return std::round(x * 10) / 10 + 0.0; };
        ImGui::Text("%+.1f, %+.1f", tenth(c["h"].get<double>()), tenth(c["v"].get<double>()));
      } else {
        ImGui::TextUnformatted("—");
      }
      if (ImGui::IsItemHovered()) {
        hovered = static_cast<int>(k);
        ui::tooltip("Where the rough gaze was (its zero isn't known): for telling the clusters apart, not the target.");
      }
      ImGui::TableNextColumn();
      ImGui::Text("%.1f s", c.value("seconds", 0.0));
      if (ImGui::IsItemHovered()) {
        hovered = static_cast<int>(k);
        ui::tooltip("%zu fixation%s, %zu frames; first at %.1f s.", c["fixations"].size(), c["fixations"].size() == 1 ? "" : "s",
                    c.value("frames", std::size_t{0}), c["start"].is_number() ? c["start"].get<double>() : 0.0);
      }
      ImGui::BeginDisabled(!e.keep);
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##h", "h", e.h, sizeof e.h, ImGuiInputTextFlags_CharsScientific);
      if (ImGui::IsItemHovered()) hovered = static_cast<int>(k);
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-FLT_MIN);
      ImGui::InputTextWithHint("##v", "v", e.v, sizeof e.v, ImGuiInputTextFlags_CharsScientific);
      if (ImGui::IsItemHovered()) hovered = static_cast<int>(k);
      ImGui::EndDisabled();
      ImGui::PopID();
    }
    ImGui::EndTable();
    if (hovered >= 0) fx.hovered = hovered;
    ui::caption("Targets in degrees from straight ahead: h right, v up (Fick angles, as gaze).");
  }

  // ---- A procedure that refines as frames come (PLUGINS-SPEC 8.8.4, UI-SPEC 12) ----

  // From eye movements: each eye on the latest frame as the model so far places it, and its score.
  struct RefiningEye {
    std::string key;
    ImU32 color = col::kLeft;
    int camera = -1;
    oi::Rect region;  // the eye's view on its camera, full-sensor px
    bool shown = false, turned = false;
    oi::EyeInImage drawn;
    std::vector<double> scores;
    oi::Json info = oi::Json::object();  // its part of the reply: the globe, the frames, the range, the spread
  };
  struct RefiningImage {
    Texture texture;
    oi::Rect roi;
  };
  struct Refining {
    std::string component;
    oi::Json reply = oi::Json::object();
    std::map<int, RefiningImage> images;  // the latest frame's, by camera
    std::uint64_t frame = ~0ull;
    std::vector<RefiningEye> eyes;
    double asked = 0;
    bool asking = false;
    std::string error;
  };

  /// Asks how the procedure stands (calibration.refining), twice a second, one request at a time.
  void fetch_refining(const oi::Json& status) {
    const std::string component = status.value("component", std::string());
    if (refining_.component != component) {
      for (auto& [c, im] : refining_.images) im.texture.release();
      refining_ = Refining{};
      refining_.component = component;
    }
    if (refining_.asking || oi::now() - refining_.asked < 0.5) return;
    refining_.asking = true;
    refining_.asked = oi::now();
    client_->run("calibration.refining", oi::Json::object(), [this, component](const oi::Client::Reply& r) {
      if (refining_.component != component) return;
      refining_.asking = false;
      refining_.error = r.ok ? "" : r.error;
      if (!r.ok) return;
      refining_.reply = r.result;
      const oi::Json frame = r.result.value("frame", oi::Json::object());
      const std::uint64_t number = frame.value("number", ~0ull);
      if (number != refining_.frame) {
        refining_.frame = number;
        for (const auto& im : frame.value("images", oi::Json::array())) {
          const auto gray = oi::base64_decode(im.value("pixels", std::string()));
          const int width = im.value("width", 0), height = im.value("height", 0);
          if (width <= 0 || height <= 0 || gray.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) continue;
          RefiningImage& pi = refining_.images[im.value("camera", -1)];
          const oi::Json roi = im.value("roi", oi::Json::array({0, 0, width, height}));
          pi.roi = {roi[0].get<int>(), roi[1].get<int>(), roi[2].get<int>(), roi[3].get<int>()};
          pi.texture.rgba.resize(gray.size() * 4);
          for (std::size_t i = 0; i < gray.size(); ++i) {
            pi.texture.rgba[4 * i] = pi.texture.rgba[4 * i + 1] = pi.texture.rgba[4 * i + 2] = gray[i];
            pi.texture.rgba[4 * i + 3] = 255;
          }
          pi.texture.upload(width, height);
        }
      }
      const oi::Json eyes = r.result.value("eyes", oi::Json::object());
      std::vector<RefiningEye> got;
      for (const auto& v : frame.value("views", oi::Json::array())) {
        const std::string key = v.value("eye", std::string());
        if (!eyes.contains(key)) continue;
        bool seen = false;
        for (const auto& g : got) seen = seen || g.key == key;
        if (seen) continue;
        const oi::Json& e = eyes[key];
        RefiningEye re;
        re.key = key;
        re.color = key == "left" ? col::kLeft : col::kRight;
        re.camera = v.value("camera", -1);
        const oi::Json region = v.value("region", oi::Json::array({0, 0, 0, 0}));
        re.region = {region[0].get<int>(), region[1].get<int>(), region[2].get<int>(), region[3].get<int>()};
        re.info = e;
        for (const auto& x : e.value("scores", oi::Json::array())) re.scores.push_back(x.is_number() ? x.get<double>() : NAN);
        oi::Eye3D eye;
        if (e.contains("eye") && oi::eye_3d_from_model(e["eye"], eye)) {
          oi::Quaternion q = oi::kNoTurn;
          if (const oi::Json o = e.value("orientation", oi::Json()); o.is_array() && o.size() == 4) {
            q = {.w = o[0].get<double>(), .x = o[1].get<double>(), .y = o[2].get<double>(), .z = o[3].get<double>()};
            re.turned = true;
          }
          re.shown = oi::eye_in_image(eye, q, re.drawn);
        }
        got.push_back(std::move(re));
      }
      refining_.eyes = std::move(got);
    });
  }

  /// The view that replaces the gaze field while a procedure refines as frames come: each eye on the
  /// latest frame as the model so far places it (drawn as the eye mark draws it), its numbers and its
  /// score round by round, how it stands, and Use it now / Cancel.
  void draw_refining(const oi::Json& status) {
    fetch_refining(status);
    ImGui::PushFont(ui::fonts().title);
    ImGui::Text("%s", status.value("name", std::string("Refining")).c_str());
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    ui::caption("No targets, nothing asked of the subject: the eyes' own movements, as the frames come. Each globe goes "
                "where its iris unwraps the same on every frame but for torsion. It ends when the eyes have turned enough "
                "and the globes have settled, then fits again from two other moments to say how well each globe is known.");
    if (!refining_.error.empty()) ImGui::TextColored(col::vec(col::kWarn), "%s", refining_.error.c_str());
    const std::string message = refining_.reply.value("message", status.value("message", std::string()));
    if (!message.empty()) ImGui::TextUnformatted(message.c_str());
    ImGui::PopTextWrapPos();
    ImGui::ProgressBar(status.value("progress", 0.0f), ImVec2(-FLT_MIN, ImGui::GetFrameHeight()),
                       status.value("phase", std::string()).c_str());
    ImGui::Spacing();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 16;
    const float line = ImGui::GetFrameHeightWithSpacing();
    const int n = std::max<int>(1, static_cast<int>(refining_.eyes.size()));
    const float w = (avail.x - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    const float plot_h = 110;
    const float side = std::max(120.0f, std::min(w, avail.y - plot_h - line * 6.5f));
    if (refining_.eyes.empty()) ui::caption("No eye yet: waiting for frames with a pupil.");
    for (std::size_t k = 0; k < refining_.eyes.size(); ++k) {
      if (k > 0) ImGui::SameLine(0, gap);
      ImGui::BeginGroup();
      ImGui::PushID(static_cast<int>(k));
      draw_refining_eye(refining_.eyes[k], side, w, plot_h);
      ImGui::PopID();
      ImGui::EndGroup();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::icon_button("use", Icon::None, "Use it now", Tone::Primary, true, 0, 120)) run("calibration.finish");
    if (ImGui::IsItemHovered()) ui::tooltip("Makes the eye model from where the globes are now, before it has settled.");
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Neutral, true, 0, 110)) run("calibration.stop");
  }

  /// One eye on the latest frame with the model so far drawn, its numbers, and its score per round.
  void draw_refining_eye(const RefiningEye& e, float side, float width, float plot_h) {
    const auto it = refining_.images.find(e.camera);
    if (it == refining_.images.end()) {
      ui::caption("No image of the %s eye.", e.key.c_str());
    } else {
      const oi::Rect roi = it->second.roi;
      const oi::Rect region = e.region.empty() ? roi : e.region;
      const float scale = static_cast<float>(side / std::max(region.width, region.height));
      const ImVec2 size(static_cast<float>(region.width) * scale, static_cast<float>(region.height) * scale);
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      auto to_screen = [&](double x, double y) {
        return ImVec2(p0.x + static_cast<float>((x - region.x + 0.5) * scale), p0.y + static_cast<float>((y - region.y + 0.5) * scale));
      };
      ImGui::Dummy(size);
      ImDrawList* dl = ImGui::GetWindowDrawList();
      dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
      dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(20, 20, 24, 255));
      dl->AddImage(it->second.texture.im(), to_screen(roi.x - 0.5, roi.y - 0.5), to_screen(roi.x + roi.width - 0.5, roi.y + roi.height - 0.5));
      if (e.shown) {
        ImageMap map;
        map.to_screen = to_screen;
        map.scale = scale;
        map.corner = p0;
        map.notes = false;
        if (const oi::Json* entry = catalog_entry(refining_.component); entry && entry->contains("overlay")) {
          for (const auto& m : (*entry)["overlay"]) {
            if (m.value("mark", "") == "eye") draw_eye_model(dl, map, e.drawn, e.turned, mark_color(m), m.value("step", 15.0));
          }
        }
      }
      dl->PopClipRect();
    }
    const oi::Json& i = e.info;
    const oi::Json globe = i.value("globe", oi::Json::object());
    const oi::Json c = globe.value("center", oi::Json::array());
    ImGui::TextColored(col::vec(e.color), "%s eye", e.key == "left" ? "Left" : "Right");
    if (c.is_array() && c.size() == 2) {
      ImGui::Text("Globe at (%.1f, %.1f) px, %.4f mm a pixel", c[0].get<double>(), c[1].get<double>(), globe.value("mm_per_px", 0.0));
    }
    std::string more = std::to_string(i.value("frames", 0)) + " frames kept";
    if (const oi::Json r = i.value("range_deg", oi::Json()); r.is_object()) {
      char b[96];
      std::snprintf(b, sizeof b, "; the eye turned %.0f° × %.0f°", r["h"][1].get<double>() - r["h"][0].get<double>(),
                    r["v"][1].get<double>() - r["v"][0].get<double>());
      more += b;
    }
    if (const oi::Json sp = i.value("spread", oi::Json()); sp.is_object()) {
      char b[96];
      std::snprintf(b, sizeof b, "; within %.1f px and %.1f %% from other moments", sp.value("px", 0.0), 100 * sp.value("size", 0.0));
      more += b;
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ui::caption("%s", more.c_str());
    ImGui::PopTextWrapPos();
    // The score round by round: the mean peak correlation of the iris against the reference moment.
    if (ImPlot::BeginPlot("##score", ImVec2(width, plot_h), ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoLegend)) {
      ImPlot::SetupAxes("round", "score", ImPlotAxisFlags_AutoFit, ImPlotAxisFlags_AutoFit);
      ImPlot::SetNextLineStyle(col::vec(e.color));
      if (!e.scores.empty()) ImPlot::PlotLine("score", e.scores.data(), static_cast<int>(e.scores.size()));
      ImPlot::EndPlot();
    }
  }

  // ---- Placing the eye model by hand (PLUGINS-SPEC 8.8.1, UI-SPEC 12) ----

  // Placing the eye model by hand (PLUGINS-SPEC 8.8.1): one eye's image and what's placed on it.
  struct PlacingEye {
    std::string key;  // "left", "right"
    ImU32 color = col::kLeft;
    int camera = -1;
    oi::Rect region;  // the eye's view on its camera, full-sensor px
    double pupil_x = NAN, pupil_y = NAN;
    std::vector<ImVec2> glints;
    double iris_mm = NAN;  // the iris's true width expected, the subject's (calibration.placing gives it), mm
    // How wide the iris looks (px, Eye3D::iris_px), the circle about the pupil: where placing starts
    // (found on the frame, a step's, the eye model in effect's: `iris_from`; the edge found,
    // `iris_points`), then as the hand sets it (`iris_set`); NaN when nothing says and it isn't set.
    double iris_px = NAN, start_iris_px = NAN;
    std::string iris_from;
    std::vector<ImVec2> iris_points;
    bool iris_set = false;
    double shown_iris_mm = NAN;  // the iris's true width as previewed: what shows it through the eye placed
    oi::EyeCamera rig;  // the camera seen from the eye, the rig's
    // What's placed: the globe's center (px), the pixel size at the eye, the eye's shape, kappa.
    double cx = 0, cy = 0, mm_per_px = 0.07, kappa_h = 0, kappa_v = 0;
    oi::EyeShape shape;
    oi::Json start = oi::Json::object();  // where placing started, and why
    std::string from;
    // The eye's corners, for the lids on the eye model (PLUGINS-SPEC 24.10): the eye model in
    // effect's, else the typical ones, where they show; they move with the globe, and are sent when
    // there are some.
    bool corners = false;
    double inner_x = NAN, inner_y = NAN, outer_x = NAN, outer_y = NAN;
    oi::Json start_corners = oi::Json();
    std::string corners_from;
    float zoom = 1.0f;
    double view_x = 0, view_y = 0;  // the middle of what's shown when zoomed
    int drag = 0;  // what the mouse holds: 1 the globe, 2 its edge, 4 the inner corner, 5 the outer, 6 the iris's edge
    double press_globe_mm = 0, press_r = 0, press_cx = 0, press_cy = 0, press_iris = 0;  // an edge taken: the globe's radius (mm), where
    // How what's placed shows (calibration.preview): the eye as Apply would place it, turned by the
    // pupil (`turned`; none: the globe's outline alone), drawn as the eye mark draws it; or why it
    // isn't placed.
    bool shown = false, turned = false;
    oi::EyeInImage drawn;
    std::string why;
  };
  struct PlacingImage {
    Texture texture;
    oi::Rect roi;
  };
  struct Placing {
    std::uint64_t frame = ~0ull;  // the frame held
    std::string component, procedure, error;
    std::map<int, PlacingImage> images;  // by camera
    std::vector<PlacingEye> eyes;
    bool zero = false, follow = false;
    bool advanced = false;  // the model's other numbers shown, to type in: not the normal use
    std::string previewed;  // the placement the drawings are for, or asked for
    bool previewing = false;  // asked, no reply yet
  };
  /// A camera's image held (gray, base64, with its roi on the sensor), as calibration.placing and
  /// cameras.iris give it; false when it isn't one.
  static bool held_image(const oi::Json& im, PlacingImage& out) {
    const auto gray = oi::base64_decode(im.value("pixels", std::string()));
    const int width = im.value("width", 0), height = im.value("height", 0);
    if (width <= 0 || height <= 0 || gray.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height)) return false;
    const oi::Json roi = im.value("roi", oi::Json::array({0, 0, width, height}));
    out.roi = {roi[0].get<int>(), roi[1].get<int>(), roi[2].get<int>(), roi[3].get<int>()};
    out.texture.rgba.resize(gray.size() * 4);
    for (std::size_t i = 0; i < gray.size(); ++i) {
      out.texture.rgba[4 * i] = out.texture.rgba[4 * i + 1] = out.texture.rgba[4 * i + 2] = gray[i];
      out.texture.rgba[4 * i + 3] = 255;
    }
    out.texture.upload(width, height);
    return true;
  }
  // Calibrating the cameras by the iris (PLUGINS-SPEC 8.14 (d), UI-SPEC 12): the frame held, each
  // camera's image, and each eye's pupil with the iris's circle about it.
  struct IrisMark {
    int camera = 0;
    std::string key;            // the eye: "left", "right"
    double px = NAN, py = NAN;  // its pupil's center
    double width = NAN;         // the circle: how wide its iris looks, px
    bool set = false;           // dragged or typed here, not as found
    std::vector<ImVec2> points;  // the edge found
  };
  struct CamerasByIris {
    bool open = false;      // its view, in place of the gaze field
    std::uint64_t frame = 0;
    std::map<int, PlacingImage> images;  // by camera
    std::vector<IrisMark> marks;
    double distance_mm = 0;
    int dragging = -1;  // the mark whose circle the mouse holds
    std::string error;
  };
  CamerasByIris cams_;
  double smoke_close_tool_at_ = 0;  // smoke: when --camera-return closes the tool
  bool iris_popup_ = false;           // the quick calibration by the iris, open over Calibrate
  bool cams_from_calibrate_ = false;  // the Rig's tool was asked for from Calibrate: closing it goes back


  /// By the iris: holds the frame shown now (cameras.iris): each camera's image, each eye's pupil
  /// and the iris found about it, and the rig's distance to start from.
  void cameras_hold() {
    for (auto& [c, im] : cams_.images) im.texture.release();
    cams_ = CamerasByIris{};
    cams_.open = true;
    oi::Json w;
    try {
      w = client_->call("cameras.iris");
    } catch (const std::exception& e) {
      cams_.error = e.what();
      return;
    }
    cams_.frame = w.value("frame", std::uint64_t{0});
    for (const auto& c : w.value("cameras", oi::Json::array())) {
      const int camera = c.value("camera", -1);
      PlacingImage pi;
      if (held_image(c, pi)) cams_.images[camera] = std::move(pi);
      if (!(cams_.distance_mm > 0)) cams_.distance_mm = std::max(0.0, c.value("distance_mm", 0.0));
      for (const auto& e : c.value("eyes", oi::Json::array())) {
        IrisMark m;
        m.camera = camera;
        m.key = e.value("eye", std::string());
        if (e.contains("pupil")) {
          m.px = e["pupil"][0].get<double>();
          m.py = e["pupil"][1].get<double>();
        }
        if (e.contains("iris_px")) m.width = e["iris_px"].get<double>();
        for (const auto& q : e.value("points", oi::Json::array())) m.points.emplace_back(q[0].get<float>(), q[1].get<float>());
        cams_.marks.push_back(std::move(m));
      }
    }
  }

  /// How a camera is known (rig.cameraN.calibration), said plainly (the PI: "something like
  /// 'calibration approximated by iris size'").
  static const char* camera_known_text(const std::string& k) {
    return k == "typed"   ? "calibration typed in"
           : k == "iris"  ? "calibration approximated by the iris's size"
           : k == "board" ? "calibrated with the printed dot grid"
                          : "not calibrated";
  }

  /// The ways to calibrate the cameras (PLUGINS-SPEC 8.14 (d)), each for every camera of the rig at once.
  struct CameraWay {
    const char* id;
    const char* name;
    const char* what;
  };
  static constexpr CameraWay kCameraWays[] = {
      {"iris", "By the iris",
       "The subject looks into the camera; each iris is marked (found when it shows), and the distance from the camera to "
       "the front of the eye typed, roughly. Ballpark, and the setup's: it holds for the next subject."},
      {"board", "With the printed dot grid",
       "The old OpenIris's page of dot grids, printed and held where the eyes go, facing the cameras, moved in known steps "
       "toward them: each camera's lens and pose measured, with their error. Needs the page and calipers, and to measure "
       "the distance, a micrometer stage or spacers."}};

  /// Starts calibrating every camera of the rig (way "iris" or "board"): its tool, in Settings, Rig.
  /// A camera calibration asked for while not tracking (the PI, 2026-11-24): tracking was started for
  /// it, and it opens once the first frame is in; dropped if tracking didn't start.
  void open_pending_camera_calibration() {
    if (camera_way_pending_.empty()) return;
    if (running()) {
      if (!client_->display().sample) return;  // the first frame isn't here yet
      calibrate_cameras(std::exchange(camera_way_pending_, std::string()));
    } else if (idle() && !busy_) {
      camera_way_pending_.clear();  // it didn't start (the error says why)
    }
  }

  void calibrate_cameras(std::string_view way) {
    if (way == "iris") {
      cameras_hold();
    } else {
      grid_close();
      grid_cal_.open = true;
    }
  }

  /// Calibrate's word on the cameras (UI-SPEC 12, D573): nothing when every camera is known by the dot grid or
  /// typed in; one muted line when one is only approximated by the iris; while one isn't calibrated, a notice
  /// with the quick way (a popup) and the way to the Rig, where the tool is.
  void draw_cameras_notice(const oi::Json& list) {
    const oi::Json cams = list.value("cameras", oi::Json::array());
    bool none = false, iris = false;
    for (const auto& c : cams) {
      const std::string k = c.value("calibration", "none");
      none = none || k == "none";
      iris = iris || k == "iris";
    }
    if (none) {
      ui::begin_card("cameras");
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col::vec(col::kWarn), "The cameras aren't calibrated: nothing that needs them can run.");
      ImGui::PopTextWrapPos();
      const bool busy = cams_.open || grid_cal_.open || calibration_status().value("active", false);
      const bool can = running() && !busy;
      if (ui::icon_button("quick", Icon::Play, "Quick, by the iris", can ? Tone::Primary : Tone::Neutral, can)) {
        iris_popup_ = true;
        cameras_hold();
      }
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip("%s", !running() ? "Start tracking first: the cameras must be live."
                          : busy     ? "A calibration is open or running."
                                     : "The subject looks into the camera; each iris is marked, and that is how big the eye is. "
                                       "Ballpark: improve it in Settings, Rig.");
      }
      ImGui::SameLine(0, 10);
      if (ui::icon_button("setup", Icon::None, "Set up the cameras\xE2\x80\xA6", Tone::Neutral)) set_up_cameras_from_calibrate();
      if (ImGui::IsItemHovered()) ui::tooltip("Opens Settings, Rig: the camera calibration, with the printed dot grid or by the iris.");
      ui::end_card();
      ImGui::Spacing();
    } else if (iris) {
      ImGui::PushTextWrapPos(0);
      ui::caption("Image scale from the iris's size, approximate. For an exact one, calibrate the cameras in Settings, Rig.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
    }
  }

  /// "Set up the cameras…": Settings, Rig, where the tool is; closing the tool comes back to Calibrate.
  void set_up_cameras_from_calibrate() {
    cams_from_calibrate_ = true;
    open_settings(static_cast<int>(Tab::Rig));
  }

  /// The quick calibration by the iris (D573): a popup over whatever is shown, large images, the same view as the Rig's tool.
  void draw_iris_popup() {
    constexpr const char* kName = "Cameras, by the iris";
    if (iris_popup_ && !ImGui::IsPopupOpen(kName)) ImGui::OpenPopup(kName);
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(vp->WorkSize.x * 0.88f, vp->WorkSize.y * 0.9f), ImGuiCond_Appearing);
    bool open = true;
    if (!ImGui::BeginPopupModal(kName, &open, ImGuiWindowFlags_NoMove)) return;
    if (iris_popup_ && open) draw_cameras_iris();
    if (!iris_popup_ || !open) {
      if (iris_popup_) close_camera_tool();  // its own close button
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }

  /// Closes whichever camera calibration is open (its images and a hold running are let go); asked for from
  /// Calibrate, it comes back there with Settings closed (D573). Nothing is left pending.
  void close_camera_tool() {
    for (auto& [c, im] : cams_.images) im.texture.release();
    cams_ = CamerasByIris{};
    grid_close();
    iris_popup_ = false;
    camera_way_pending_.clear();
    if (std::exchange(cams_from_calibrate_, false)) {
      view_ = View::Calibrate;
      close_settings_confirmed();  // the calibration is a change to the profile: quitting asks, a toast said so
    }
  }

  /// By the iris (UI-SPEC 12): the frame held, each camera's image with a circle about each pupil
  /// (dragged from the pupil out to the iris's edge, or its width typed), the distance typed, Apply.
  void draw_cameras_iris() {
    ui::begin_card("cameras_iris", ImGui::GetContentRegionAvail().y);
    ui::card_title("Cameras, by the iris");
    ImGui::PushTextWrapPos(0);
    ui::caption("Put the subject, or fake eyes, at the expected position, looking into the camera. Frame %llu, held. The subject looks into the camera, so each iris shows round (hold another frame if it "
                "doesn't). Each circle about a pupil is how wide its iris looks, white to white: found when its edge shows "
                "(the dots); drag from the pupil out to the iris's edge, or type its width. With the distance from the camera "
                "to the front of the eye, roughly, and the subject's typical iris, they make each camera (PLUGINS-SPEC 8.14).",
                static_cast<unsigned long long>(cams_.frame));
    if (!cams_.error.empty()) ImGui::TextColored(col::vec(col::kWarn), "%s", cams_.error.c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 16;
    const int n = std::max(1, static_cast<int>(cams_.images.size()));
    const float each = (avail.x - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    const float max_h = std::max(120.0f, avail.y - ImGui::GetFrameHeightWithSpacing() * 7);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    int k = 0;
    for (auto& [camera, im] : cams_.images) {
      if (k++ > 0) ImGui::SameLine(0, gap);
      const auto iw = static_cast<float>(im.texture.width), ih = static_cast<float>(im.texture.height);
      if (!(iw > 0) || !(ih > 0)) continue;
      const float scale = std::min(each / iw, max_h / ih);
      const ImVec2 size(iw * scale, ih * scale);
      ImGui::BeginGroup();
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      ImGui::InvisibleButton(("##iris" + std::to_string(camera)).c_str(), size);
      // Full-sensor px to the screen and back: pixel i of the image is roi.x + i.
      auto to_screen = [&](double x, double y) {
        return ImVec2(p0.x + static_cast<float>((x - im.roi.x + 0.5) * scale), p0.y + static_cast<float>((y - im.roi.y + 0.5) * scale));
      };
      const double mx = (io.MousePos.x - p0.x) / scale - 0.5 + im.roi.x, my = (io.MousePos.y - p0.y) / scale - 0.5 + im.roi.y;
      if (ImGui::IsItemActivated()) {
        // The circle the mouse takes: the nearest pupil's in this camera.
        double best = 1e18;
        for (std::size_t i = 0; i < cams_.marks.size(); ++i) {
          const IrisMark& m = cams_.marks[i];
          if (m.camera != camera || std::isnan(m.px)) continue;
          if (const double d = std::hypot(mx - m.px, my - m.py); d < best) best = d, cams_.dragging = static_cast<int>(i);
        }
      }
      if (ImGui::IsItemActive() && cams_.dragging >= 0) {
        IrisMark& m = cams_.marks[static_cast<std::size_t>(cams_.dragging)];
        m.width = std::clamp(2 * std::hypot(mx - m.px, my - m.py), 4.0, 4000.0);
        m.set = true;
      }
      if (!ImGui::IsItemActive()) cams_.dragging = -1;
      dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
      dl->AddImage(im.texture.im(), p0, ImVec2(p0.x + size.x, p0.y + size.y));
      for (const IrisMark& m : cams_.marks) {
        if (m.camera != camera || std::isnan(m.px)) continue;
        const ImU32 color = m.key == "left" ? col::kLeft : col::kRight;
        const ImVec2 c = to_screen(m.px, m.py);
        dl->AddLine(ImVec2(c.x - 4, c.y), ImVec2(c.x + 4, c.y), col::kText, 1.5f);
        dl->AddLine(ImVec2(c.x, c.y - 4), ImVec2(c.x, c.y + 4), col::kText, 1.5f);
        if (std::isfinite(m.width)) dl->AddCircle(c, static_cast<float>(m.width / 2 * scale), color, 96, 2.0f);
        if (!m.set) {
          for (const ImVec2& q : m.points) dl->AddCircleFilled(to_screen(q.x, q.y), 2.0f, col::alpha(color, 200));
        }
      }
      dl->PopClipRect();
      ImGui::EndGroup();
    }
    ImGui::Spacing();
    ImGui::PushItemWidth(std::min(avail.x, 520.0f) * 0.4f);
    for (std::size_t i = 0; i < cams_.marks.size(); ++i) {
      IrisMark& m = cams_.marks[i];
      ImGui::PushID(static_cast<int>(i));
      double w = std::isfinite(m.width) ? m.width : 0.0;
      const double lo = 0.0, hi = 4000.0;
      char label[96];
      std::snprintf(label, sizeof label, "%s eye: iris width in the image, px", m.key == "left" ? "Left" : "Right");
      if (ImGui::DragScalar(label, ImGuiDataType_Double, &w, 0.1f, &lo, &hi, "%.1f") && w > 0) {
        m.width = w;
        m.set = true;
      }
      ImGui::SameLine();
      ui::caption("%s", std::isnan(m.px) ? "no pupil on this frame" : m.set ? "set here" : std::isfinite(m.width) ? "found" : "not found: drag or type it");
      ImGui::PopID();
    }
    ImGui::PopItemWidth();
    // The distance is the rig's: only the focal length changes (the PI, 2026-11-23).
    ImGui::PushTextWrapPos(0);
    if (cams_.distance_mm > 0) {
      ui::caption("The front of the eye %.1f mm from the camera, as the rig has it (Settings, Rig): only the focal length "
                  "changes, the cameras stay where they are.",
                  cams_.distance_mm);
    } else {
      ui::caption("The eye as far from the camera as the rig has it (Settings, Rig): only the focal length changes.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    bool every = !cams_.images.empty();
    for (const auto& [camera, im] : cams_.images) {
      bool one = false;
      for (const IrisMark& m : cams_.marks) one = one || (m.camera == camera && std::isfinite(m.width) && m.width > 0);
      every = every && one;
    }
    const bool can = every;
    if (ui::icon_button("apply", Icon::None, "Apply", Tone::Primary, can, 0, 110)) {
      oi::Json cameras = oi::Json::array();
      for (const auto& [camera, im] : cams_.images) {
        oi::Json widths = oi::Json::array();
        for (const IrisMark& m : cams_.marks) {
          if (m.camera == camera && std::isfinite(m.width) && m.width > 0) widths.push_back(m.width);
        }
        cameras.push_back({{"camera", camera}, {"iris_px", widths}});
      }
      try {
        (void)client_->call("cameras.by_iris", {{"cameras", cameras}});
        notify("Cameras calibrated by the iris: in the profile in use; save it to keep them.");
        close_camera_tool();
      } catch (const std::exception& e) {
        cams_.error = e.what();
      }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", can ? "Each camera's focal length from its iris, the camera where the rig has it: in the profile "
                              "(save it to keep it), and logged."
                            : "Every camera needs an iris marked.");
    }
    ImGui::SameLine();
    if (ui::icon_button("again", Icon::Reset, "Hold another frame", Tone::Ghost)) cameras_hold();
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Close", Tone::Ghost)) close_camera_tool();
    ui::end_card();
  }

  // ---- The cameras with the printed dot grid (PLUGINS-SPEC 8.14 (d), UI-SPEC 12) ----
  // The old OpenIris's camera calibration: its page of dot grids held where the eyes go, facing the
  // cameras, captured at known positions along the head's forward axis; each camera's lens and pose
  // fitted and shown with their error, applied, and the rig shown. Its view takes the gaze field's
  // place, as by the iris's does.

  /// Opens a web page in the system's browser, without waiting.
  static void open_link(const std::string& url) {
#if defined(__APPLE__)
    const std::string cmd = "open \"" + url + "\"";
#elif defined(_WIN32)
    const std::string cmd = "start \"\" \"" + url + "\"";
#else
    const std::string cmd = "xdg-open \"" + url + "\"";
#endif
    std::thread([cmd] { [[maybe_unused]] const int r = std::system(cmd.c_str()); }).detach();
  }

  struct GridCamera {
    PlacingImage image;
    std::string eye;      // the eye it sees: "left", "right", "both"
    oi::Json grid;        // as cameras.target found it; null when none
    std::string problem;  // what keeps it from being a view; empty when nothing does
  };
  struct GridView {
    double position_mm = 0;
    int frames = 0;
    std::map<int, oi::Json> grids;        // by camera: the ones that can be used
    std::map<int, std::string> problems;  // the others, and why
  };
  struct CamerasByGrid {
    bool open = false;
    int step = 0;  // 0 what's needed, 1 the views, 2 the results
    double ruler_x = oi::kTargetRulerMm, ruler_y = oi::kTargetRulerMm;
    double eye_behind = 10, distance = 0, position = 0;
    int frames = 20;
    bool k1 = true;
    std::map<int, GridCamera> cameras;  // as last held
    int held_frames = 0;
    std::vector<GridView> views;
    oi::Json results;  // cameras.by_target's, for the views as they are
    std::string error;
    double next_look = 0;  // when to hold the next frame for the live look
  };
  struct GridHold {  // frames held off the UI thread
    bool capture = false;
    double position_mm = 0;
    bool done = false;
    oi::Json result;
    std::string error;
  };
  CamerasByGrid grid_cal_;
  std::thread grid_thread_;
  std::mutex grid_mutex_;                // guards a hold's result while its thread runs
  std::shared_ptr<GridHold> grid_hold_;  // the hold running, or done and not yet taken (the UI thread's)

  void grid_close() {
    if (grid_thread_.joinable()) grid_thread_.join();
    grid_hold_.reset();
    for (auto& [c, gc] : grid_cal_.cameras) gc.image.texture.release();
    grid_cal_ = CamerasByGrid{};
  }

  /// Holds the frames shown (cameras.target) off the UI thread: one for the live look, or the frames
  /// typed, averaged, for a view at the position typed.
  void grid_hold(bool capture) {
    if (grid_hold_) return;  // one at a time
    if (grid_thread_.joinable()) grid_thread_.join();
    auto hold = std::make_shared<GridHold>();
    hold->capture = capture;
    hold->position_mm = grid_cal_.position;
    grid_hold_ = hold;
    const int frames = capture ? grid_cal_.frames : 1;
    grid_thread_ = std::thread([this, hold, frames] {
      oi::Json r;
      std::string error;
      try {
        r = client_->call("cameras.target", {{"frames", frames}});
      } catch (const std::exception& e) {
        error = e.what();
      }
      std::lock_guard lock(grid_mutex_);
      hold->result = std::move(r);
      hold->error = std::move(error);
      hold->done = true;
    });
  }

  /// Takes a hold that's done: each camera's image and grid; a capture becomes a view.
  void grid_take() {
    if (!grid_hold_) return;
    {
      std::lock_guard lock(grid_mutex_);
      if (!grid_hold_->done) return;
    }
    const std::shared_ptr<GridHold> hold = std::move(grid_hold_);
    grid_hold_.reset();
    CamerasByGrid& g = grid_cal_;
    if (!hold->error.empty()) {
      g.error = hold->error;
      return;
    }
    g.error.clear();
    g.held_frames = hold->result.value("frames", 0);
    GridView view;
    view.position_mm = hold->position_mm;
    view.frames = g.held_frames;
    for (const auto& c : hold->result.value("cameras", oi::Json::array())) {
      const int camera = c.value("camera", -1);
      GridCamera& gc = g.cameras[camera];
      (void)held_image(c, gc.image);
      gc.eye = c.value("eye", std::string("both"));
      gc.grid = c.value("grid", oi::Json());
      gc.problem = c.value("problem", std::string());
      // The distance to start from: the rig's now, from the camera to the page.
      if (!(g.distance > 0)) g.distance = std::max(1.0, c.value("to_eye_mm", 0.0) - g.eye_behind);
      if (gc.problem.empty() && gc.grid.is_object()) {
        view.grids[camera] = gc.grid;
      } else {
        view.problems[camera] = gc.problem;
      }
    }
    if (hold->capture) {
      if (view.grids.empty()) {
        g.error = "Not captured: no camera sees a grid it can use.";
      } else {
        g.views.push_back(std::move(view));
        g.results = oi::Json();
      }
    }
  }

  /// "the left eye's camera", "the camera for both eyes"; capitalized for a title.
  /// A step's body: what's left of the card above a row of buttons, scrolling.
  static void grid_body_begin(const char* id) {
    const float footer = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y * 4 + 1;
    ImGui::BeginChild(id, ImVec2(0, std::max(120.0f, ImGui::GetContentRegionAvail().y - footer)));
  }
  static void grid_body_end() {
    ImGui::EndChild();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
  }

  static std::string grid_camera_name(const std::string& eye, bool capital = true) {
    std::string name = eye == "both" ? "the camera for both eyes" : "the " + eye + " eye's camera";
    if (capital) name[0] = 'T';
    return name;
  }

  /// The procedure's view: what's needed, the views of the page, the results.
  void draw_cameras_grid() {
    grid_take();
    CamerasByGrid& g = grid_cal_;
    ui::begin_card("cameras_grid", ImGui::GetContentRegionAvail().y);  // the column's height: each step scrolls above its buttons
    ui::card_title("Cameras, with the printed dot grid");
    ImGui::PushTextWrapPos(0);
    ui::caption("Put the printed page at the expected position, where the eyes go, facing the cameras.");
    ImGui::PopTextWrapPos();
    const char* steps[] = {"1  What's needed", "2  Views of the page", "3  Results"};
    for (int i = 0; i < 3; ++i) {
      if (i > 0) {
        ImGui::SameLine(0, 8);
        ImGui::TextColored(col::vec(col::kTextFaint), "›");
        ImGui::SameLine(0, 8);
      }
      ImGui::TextColored(col::vec(i == g.step ? col::kAccent : col::kTextFaint), "%s", steps[i]);
    }
    ImGui::Spacing();
    if (!g.error.empty()) {
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col::vec(col::kWarn), "%s", g.error.c_str());
      ImGui::PopTextWrapPos();
    }
    if (g.step == 0) {
      draw_grid_needed();
    } else if (g.step == 1) {
      draw_grid_views();
    } else {
      draw_grid_results();
    }
    ui::end_card();
  }

  /// What's needed (the old OpenIris's user manual, camera-calibration.md): the page and how to print
  /// it, the printer's scale, where the page goes, and the steps.
  void draw_grid_needed() {
    CamerasByGrid& g = grid_cal_;
    // The cameras once (again each second until it works): the rig's distance to start from.
    if (!idle() && !(g.distance > 0) && !grid_hold_ && ImGui::GetTime() >= g.next_look) {
      grid_hold(false);
      g.next_look = ImGui::GetTime() + 1.0;
    }
    const float field = std::min(ImGui::GetContentRegionAvail().x, 560.0f) * 0.32f;
    auto paragraph = [](const char* text) {
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(text);
      ImGui::PopTextWrapPos();
    };
    auto heading = [](const char* text) {
      ImGui::Spacing();
      ImGui::PushFont(ui::fonts().title);
      ImGui::TextUnformatted(text);
      ImGui::PopFont();
    };
    grid_body_begin("##needed");
    ImGui::PushTextWrapPos(0);
    ui::caption("Eye cameras see 3 to 4 cm with a few mm in focus, so a board tilted about doesn't work: it's mostly out of "
                "focus, with almost no perspective to measure. Instead a page of flat dot grids sits where the eyes go, facing "
                "the cameras, and moves in known steps along the head's forward axis, staying in focus. How the dots grow and "
                "move between steps gives each camera's distance and angles; both cameras at once.");
    ImGui::PopTextWrapPos();
    heading("1. The page");
    paragraph("Print it at 100 % (Actual size, no fit to page) on a laser printer, on matte paper: inkjet ink can be invisible "
              "in infrared (check that the dots look black in the camera), and glossy paper reflects the lights. Glue it flat "
              "on something rigid.");
    if (ui::icon_button("pdf", Icon::None, "Open the printable page (PDF)", Tone::Neutral)) open_link(oi::kTargetPdfUrl);
    if (ImGui::IsItemHovered()) ui::tooltip("%s", oi::kTargetPdfUrl);
    heading("2. The printer's scale");
    paragraph("Measure the print's two 150 mm rulers with calipers or a good ruler: printers scale a little (about 1 mm over "
              "150 mm is common), and differently across and up and down.");
    ImGui::PushItemWidth(field);
    const double rmin = 100, rmax = 200;
    ImGui::DragScalar("The horizontal ruler measures, mm", ImGuiDataType_Double, &g.ruler_x, 0.01f, &rmin, &rmax, "%.2f");
    ImGui::DragScalar("The vertical ruler measures, mm", ImGuiDataType_Double, &g.ruler_y, 0.01f, &rmin, &rmax, "%.2f");
    ImGui::PopItemWidth();
    {
      const double sx = 100 * (g.ruler_x / oi::kTargetRulerMm - 1), sy = 100 * (g.ruler_y / oi::kTargetRulerMm - 1);
      auto way = [](double s) {
        char b[48];
        if (std::abs(s) < 0.005) return std::string("as designed");
        std::snprintf(b, sizeof b, "%.2f %% %s", std::abs(s), s > 0 ? "larger" : "smaller");
        return std::string(b);
      };
      ImGui::PushTextWrapPos(0);
      ui::caption("The print: %s across, %s up and down. The grids' pitch is taken from these.", way(sx).c_str(), way(sy).c_str());
      if (std::abs(sx) > 2 || std::abs(sy) > 2) {
        ImGui::TextColored(col::vec(col::kWarn), "More than 2 %% off: was it printed at 100 %% (Actual size)?");
      }
      ImGui::PopTextWrapPos();
    }
    heading("3. Where it goes");
    paragraph("Hold the page where the eyes go: upright in front of the face, facing the cameras, level, the midline on the "
              "nose. Each eye has its grid, 63 mm apart, the missing dots at its center where the pupil would be; the subject's "
              "right eye's grid is on the page's left (cut the grids apart for another eye distance). Use one size for both "
              "eyes: A, or B (bigger dots) if the image is blurry. Something holds it: a plate on the chin rest or bite bar, or "
              "a 3D printed insert for goggles.");
    ImGui::PushItemWidth(field);
    const double emin = 0, emax = 30;
    ImGui::DragScalar("The eye's center of rotation behind the page, mm", ImGuiDataType_Double, &g.eye_behind, 0.1f, &emin, &emax,
                      "%.1f");
    if (ImGui::IsItemHovered()) ui::tooltip("About 10 mm with the page where the pupils are.");
    ImGui::PopItemWidth();
    heading("4. The steps");
    paragraph("To measure the distance and the angles, move the page forward and back in known steps along the head's forward "
              "axis while it stays in focus: a small micrometer stage (10 to 13 mm of travel, 0.01 mm marks) or spacers of known "
              "thickness. Any tilt of the stage shows as tilt of the cameras. Without them, the distance is assumed: measure it "
              "from the page to the lens's center, near its aperture (the iris ring), not its front or the sensor; through a "
              "mirror, along the light's path. The focal length is only as good as that distance (5 mm off at 60 mm is 8 % "
              "off); the pixels per mm at the page and the roll don't depend on it.");
    ImGui::PushItemWidth(field);
    const double dmin = 1, dmax = 3000;
    ImGui::DragScalar("From the camera to the page, if one position only, mm", ImGuiDataType_Double, &g.distance, 0.5f, &dmin,
                      &dmax, g.distance > 0 ? "%.1f" : "as the rig says");
    ImGui::PopItemWidth();
    ImGui::Checkbox("Fit the lens's radial distortion (k1)", &g.k1);
    ImGui::Spacing();
    if (ui::icon_button("manual", Icon::None, "More in the user manual", Tone::Neutral)) open_link(oi::kTargetManualUrl);
    if (ImGui::IsItemHovered()) ui::tooltip("%s", oi::kTargetManualUrl);
    grid_body_end();
    if (ui::icon_button("next", Icon::StepForward, "Next: the views", Tone::Primary)) {
      g.step = 1;
      g.next_look = 0;
    }
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) grid_close();
  }

  /// The cameras' images as last held, side by side: the dots found (green when the camera can use
  /// them, amber when not) and the grid's center (a red cross), each camera's state under it.
  void draw_grid_images(float max_h) {
    CamerasByGrid& g = grid_cal_;
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 16;
    const int n = std::max(1, static_cast<int>(g.cameras.size()));
    const float each = (avail.x - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    int k = 0;
    for (auto& [camera, gc] : g.cameras) {
      const auto iw = static_cast<float>(gc.image.texture.width), ih = static_cast<float>(gc.image.texture.height);
      if (!(iw > 0) || !(ih > 0)) continue;
      if (k++ > 0) ImGui::SameLine(0, gap);
      const float scale = std::min(each / iw, max_h / ih);
      const ImVec2 size(iw * scale, ih * scale);
      ImGui::BeginGroup();
      const ImVec2 p0 = ImGui::GetCursorScreenPos();
      ImGui::Dummy(size);
      auto to_screen = [&](double x, double y) {
        return ImVec2(p0.x + static_cast<float>((x - gc.image.roi.x + 0.5) * scale), p0.y + static_cast<float>((y - gc.image.roi.y + 0.5) * scale));
      };
      dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
      dl->AddImage(gc.image.texture.im(), p0, ImVec2(p0.x + size.x, p0.y + size.y));
      if (gc.grid.is_object()) {
        const ImU32 color = gc.problem.empty() ? col::kGood : col::kWarn;
        const float r = std::max(2.0f, static_cast<float>(gc.grid.value("pitch_px", 0.0) * scale / 5));
        for (const auto& d : gc.grid.value("dots", oi::Json::array())) {
          dl->AddCircle(to_screen(d[0].get<double>(), d[1].get<double>()), r, color, 12, 1.0f);
        }
        if (gc.grid.value("fiducial", false)) {
          const oi::Json c = gc.grid.value("center", oi::Json::array({0, 0}));
          const ImVec2 at = to_screen(c[0].get<double>(), c[1].get<double>());
          const float s = std::max(6.0f, static_cast<float>(gc.grid.value("pitch_px", 0.0) * scale * 1.5));
          dl->AddLine(ImVec2(at.x - s, at.y), ImVec2(at.x + s, at.y), col::kBad, 2.0f);
          dl->AddLine(ImVec2(at.x, at.y - s), ImVec2(at.x, at.y + s), col::kBad, 2.0f);
        }
      }
      dl->PopClipRect();
      ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size.x);
      std::string state = grid_camera_name(gc.eye) + ": ";
      if (gc.grid.is_object()) {
        char b[160];
        const oi::Json grid = gc.grid.value("grid", oi::Json()), eye = gc.grid.value("eye", oi::Json());
        if (grid.is_string() && eye.is_string()) {
          std::snprintf(b, sizeof b, "grid %s, the %s eye's; ", grid.get<std::string>().c_str(), eye.get<std::string>().c_str());
          state += b;
        }
        std::snprintf(b, sizeof b, "%zu dots, %.1f px apart: ", gc.grid.value("dots", oi::Json::array()).size(), gc.grid.value("pitch_px", 0.0));
        state += b;
      }
      state += gc.problem.empty() ? "ready." : gc.problem + ".";
      ImGui::TextColored(col::vec(gc.problem.empty() ? col::kText : col::kWarn), "%s", state.c_str());
      ImGui::PopTextWrapPos();
      ImGui::EndGroup();
    }
  }

  /// The views of the page: the cameras live, each capture at a position typed, then Calculate.
  void draw_grid_views() {
    CamerasByGrid& g = grid_cal_;
    const bool live = !idle();
    // The live look, a few times a second, while no capture runs.
    if (live && !grid_hold_ && ImGui::GetTime() >= g.next_look) {
      grid_hold(false);
      g.next_look = ImGui::GetTime() + 0.25;
    }
    grid_body_begin("##views");
    ImGui::PushTextWrapPos(0);
    if (!live) {
      ImGui::TextColored(col::vec(col::kWarn), "Start tracking to see the cameras.");
    } else {
      ui::caption("Focus as for recordings. Found dots are green, and each grid's center a red cross: it must be in view, but "
                  "the cameras' windows needn't be larger than for tracking. Capture at 0, then move the page forward and back "
                  "by a known step (for example +1.5 and −1.5 mm), staying in focus, typing each position before capturing. "
                  "Forward is away from the face, toward the cameras. Both cameras are captured together.");
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    draw_grid_images(std::max(120.0f, ImGui::GetContentRegionAvail().y * 0.45f));
    ImGui::Spacing();
    const bool capturing = grid_hold_ && grid_hold_->capture;
    bool ready = false;
    for (const auto& [c, gc] : g.cameras) ready = ready || (gc.problem.empty() && gc.grid.is_object());
    ImGui::PushItemWidth(std::min(ImGui::GetContentRegionAvail().x, 560.0f) * 0.32f);
    const double pmin = -50, pmax = 50;
    ImGui::DragScalar("Page position, forward, mm", ImGuiDataType_Double, &g.position, 0.05f, &pmin, &pmax, "%.2f");
    const int fmin = 1, fmax = 500;
    ImGui::DragScalar("Frames to average", ImGuiDataType_S32, &g.frames, 0.2f, &fmin, &fmax);
    if (ImGui::IsItemHovered()) ui::tooltip("Averaged, each camera's image, to lower the noise.");
    ImGui::PopItemWidth();
    if (ui::icon_button("capture", Icon::Plus, capturing ? "Capturing…" : "Capture", Tone::Primary, live && ready && !capturing)) {
      // The live look running: the capture follows it.
      if (grid_hold_) {
        if (grid_thread_.joinable()) grid_thread_.join();
        grid_take();
      }
      grid_hold(true);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", !live ? "Start tracking first." : !ready ? "No camera sees a grid it can use." : "Averages the frames and keeps the view.");
    }
    // The views so far.
    if (!g.views.empty() && ImGui::BeginTable("##gridviews", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
      ImGui::TableSetupColumn("Position", ImGuiTableColumnFlags_WidthFixed, 90);
      ImGui::TableSetupColumn("Cameras", ImGuiTableColumnFlags_WidthStretch);
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 80);
      ImGui::TableHeadersRow();
      int remove = -1;
      for (std::size_t i = 0; i < g.views.size(); ++i) {
        const GridView& v = g.views[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%+.2f mm", v.position_mm);
        ImGui::TableNextColumn();
        std::string what;
        auto name = [&](int c) {
          const auto it = g.cameras.find(c);
          return it == g.cameras.end() ? "camera " + std::to_string(c) : grid_camera_name(it->second.eye, false);
        };
        for (const auto& [c, grid] : v.grids) {
          what += (what.empty() ? "" : "; ") + name(c) + ": " + std::to_string(grid.value("dots", oi::Json::array()).size()) + " dots";
        }
        for (const auto& [c, why] : v.problems) what += (what.empty() ? "" : "; ") + name(c) + ": not used (" + why + ")";
        char frames[40];
        std::snprintf(frames, sizeof frames, " (%d frames)", v.frames);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted((what + frames).c_str());
        ImGui::TableNextColumn();
        if (ui::icon_button("remove", Icon::Close, "Remove", Tone::Ghost)) remove = static_cast<int>(i);
        ImGui::PopID();
      }
      ImGui::EndTable();
      if (remove >= 0) {
        g.views.erase(g.views.begin() + remove);
        g.results = oi::Json();
      }
    }
    grid_body_end();
    if (ui::icon_button("calculate", Icon::StepForward, "Calculate", Tone::Primary, !g.views.empty() && !capturing)) {
      oi::Json views = oi::Json::array();
      for (const GridView& v : g.views) {
        oi::Json cams = oi::Json::array();
        for (const auto& [c, grid] : v.grids) cams.push_back({{"camera", c}, {"frames", v.frames}, {"grid", grid}});
        views.push_back({{"position_mm", v.position_mm}, {"cameras", cams}});
      }
      try {
        g.results = client_->call("cameras.by_target", {{"views", views},
                                                        {"ruler_x_mm", g.ruler_x},
                                                        {"ruler_y_mm", g.ruler_y},
                                                        {"eye_behind_mm", g.eye_behind},
                                                        {"distance_mm", g.distance},
                                                        {"k1", g.k1}});
        g.step = 2;
        g.error.clear();
      } catch (const std::exception& e) {
        g.error = e.what();
      }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", g.views.empty() ? "Capture a view first." : "Fits each camera to its views: nothing is set until Apply.");
    }
    ImGui::SameLine();
    if (ui::icon_button("back", Icon::StepBack, "Back", Tone::Ghost)) g.step = 0;
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) close_camera_tool();
  }

  /// The results: each camera's lens and pose with their error; Apply.
  void draw_grid_results() {
    CamerasByGrid& g = grid_cal_;
    const oi::Json results = g.results.value("results", oi::Json::array());
    bool all = !results.empty();
    for (const auto& r : results) all = all && !r.contains("error");
    grid_body_begin("##gridresults");
    for (const auto& r : results) {
      const std::string eye = r.value("eye", std::string("both"));
      ImGui::PushFont(ui::fonts().title);
      ImGui::TextUnformatted(grid_camera_name(eye).c_str());
      ImGui::PopFont();
      ImGui::PushTextWrapPos(0);
      if (r.contains("error")) {
        ImGui::TextColored(col::vec(col::kWarn), "Can't be calibrated: %s.", r.value("error", std::string()).c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        continue;
      }
      const bool measured = r.value("distance_measured", false);
      ui::caption("Grid %s, the %s eye's: %d views, %d dots.", r.value("grid", std::string()).c_str(),
                  r.value("grid_eye", std::string()).c_str(), r.value("views", 0), r.value("dots", 0));
      ImGui::PopTextWrapPos();
      if (ImGui::BeginTable("##fit", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("what", ImGuiTableColumnFlags_WidthStretch, 0.42f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58f);
        auto row = [](const char* what, const std::string& value, const char* help) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ui::caption("%s", what);
          if (help != nullptr && ImGui::IsItemHovered()) ui::tooltip("%s", help);
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(value.c_str());
        };
        auto fmt = [](const char* f, auto... a) {
          char b[200];
          std::snprintf(b, sizeof b, f, a...);
          return std::string(b);
        };
        std::string each;
        for (const auto& e : r.value("view_rms_px", oi::Json::array())) each += (each.empty() ? "" : ", ") + fmt("%.3f", e.get<double>());
        row("Error of the fit", fmt("%.3f px (%.1f µm at the page); each view %s px", r.value("rms_px", 0.0), r.value("rms_um", 0.0), each.c_str()),
            "How far the dots are from where the fitted camera puts them, root mean square. A small fraction of a pixel is good.");
        row("Pixels per mm at the page", fmt("%.3f", r.value("px_per_mm", 0.0)), "At the grid's center at position 0, where the pupil would be.");
        row("Focal length", measured ? fmt("%.1f ± %.1f px", r.value("focal_px", 0.0), r.value("focal_spread_px", 0.0))
                                     : fmt("%.1f px, from the distance assumed", r.value("focal_px", 0.0)),
            nullptr);
        row("From the eye's center", measured ? fmt("%.2f ± %.2f mm", r.value("distance_mm", 0.0), r.value("distance_spread_mm", 0.0))
                                              : fmt("%.2f mm, assumed", r.value("distance_mm", 0.0)),
            "The camera from the eye's center of rotation (through a mirror, its image in the mirror).");
        const double az = r.value("azimuth_deg", 0.0), el = r.value("elevation_deg", 0.0), up = r.value("head_up_deg", 0.0);
        row("Seen from the eye",
            fmt("%.2f ± %.2f° to the subject's %s, %.2f ± %.2f° %s", std::abs(az), r.value("azimuth_spread_deg", 0.0), az >= 0 ? "right" : "left",
                std::abs(el), r.value("elevation_spread_deg", 0.0), el >= 0 ? "up" : "down"),
            "The camera's direction from the eye, from straight ahead.");
        row("Head's up in the image", fmt("%.2f ± %.2f° %s from the image's up", std::abs(up), r.value("roll_spread_deg", 0.0), up >= 0 ? "clockwise" : "counterclockwise"),
            "The camera's roll.");
        row("Radial distortion k1", g.k1 ? fmt("%.4f ± %.4f", r.value("k1", 0.0), r.value("k1_spread", 0.0)) : std::string("0, not fitted"),
            "As OpenCV's. Kept in the rig; the models don't use the lens's distortion yet.");
        ImGui::EndTable();
      }
      ImGui::Spacing();
    }
    ImGui::PushTextWrapPos(0);
    ui::caption("± is a standard error from the fit's residuals, each dot's error taken as independent: a lower bound on how far "
                "off a number is. Not measured: the lens's center (kept where the rig has it) and the pixels' shape (square): a "
                "view this narrow can't tell them. Where the eye is comes from the page: its center where the pupil would be, the "
                "eye's center %.1f mm behind it, the head where a typical head is.", g.eye_behind);
    ImGui::PopTextWrapPos();
    grid_body_end();
    if (ui::icon_button("apply", Icon::None, "Apply", Tone::Primary, all)) {
      oi::Json views = oi::Json::array();
      for (const GridView& v : g.views) {
        oi::Json cams = oi::Json::array();
        for (const auto& [c, grid] : v.grids) cams.push_back({{"camera", c}, {"frames", v.frames}, {"grid", grid}});
        views.push_back({{"position_mm", v.position_mm}, {"cameras", cams}});
      }
      try {
        (void)client_->call("cameras.by_target", {{"views", views},
                                                  {"ruler_x_mm", g.ruler_x},
                                                  {"ruler_y_mm", g.ruler_y},
                                                  {"eye_behind_mm", g.eye_behind},
                                                  {"distance_mm", g.distance},
                                                  {"k1", g.k1},
                                                  {"apply", true}});
        notify("Cameras calibrated with the printed dot grid: in the profile in use; save it to keep them.");
        close_camera_tool();
      } catch (const std::exception& e) {
        g.error = e.what();
      }
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", all ? "Sets each camera's lens and pose in the rig (calibrated with the printed dot grid): in the profile in "
                              "use (save it to keep them), and logged."
                            : "Every camera must be calibrated: go back to the views.");
    }
    ImGui::SameLine();
    if (ui::icon_button("back", Icon::StepBack, "Back to the views", Tone::Ghost)) g.step = 1;
    ImGui::SameLine();
    if (ui::icon_button("cancel", Icon::None, "Cancel", Tone::Ghost)) close_camera_tool();
  }

  /// Fetches the frame held for a procedure placed by hand, once per frame: each camera's image,
  /// and for each eye what was found on it and where placing starts.
  void fetch_placing(const oi::Json& status) {
    const std::uint64_t frame = status.value("frame", std::uint64_t{0});
    if (placing_.frame == frame && placing_.component == status.value("component", std::string())) return;
    for (auto& [c, im] : placing_.images) im.texture.release();
    placing_ = Placing{};
    placing_.frame = frame;
    placing_.component = status.value("component", std::string());
    placing_.procedure = status.value("procedure", std::string());
    oi::Json w;
    try {
      w = client_->call("calibration.placing");
    } catch (const std::exception& e) {
      placing_.error = e.what();
      return;
    }
    for (const auto& im : w.value("images", oi::Json::array())) {
      PlacingImage pi;
      if (held_image(im, pi)) placing_.images[im.value("camera", -1)] = std::move(pi);
    }
    const oi::Json what = w.value("placing", oi::Json::object());
    const oi::Json eyes = what.value("eyes", oi::Json::object());
    for (const auto& v : w.value("views", oi::Json::array())) {
      const std::string key = v.value("eye", std::string());
      if (!eyes.contains(key)) continue;
      bool seen = false;  // the eye model reads each eye's first view
      for (const auto& pe : placing_.eyes) seen = seen || pe.key == key;
      if (seen) continue;
      const oi::Json& e = eyes[key];
      PlacingEye pe;
      pe.key = key;
      pe.color = key == "left" ? col::kLeft : col::kRight;
      pe.camera = v.value("camera", -1);
      const oi::Json region = v.value("region", oi::Json::array({0, 0, 0, 0}));
      pe.region = {region[0].get<int>(), region[1].get<int>(), region[2].get<int>(), region[3].get<int>()};
      if (const oi::Json p = e.value("pupil", oi::Json()); p.is_array() && p.size() == 2) {
        pe.pupil_x = p[0].get<double>();
        pe.pupil_y = p[1].get<double>();
      }
      for (const auto& g : e.value("glints", oi::Json::array())) {
        pe.glints.emplace_back(static_cast<float>(g[0].get<double>()), static_cast<float>(g[1].get<double>()));
      }
      if (!e.contains("iris_mm") || !e["iris_mm"].is_number()) {
        placing_.error = "the engine didn't give the " + key + " eye's iris width";
        continue;
      }
      pe.iris_mm = e["iris_mm"].get<double>();
      if (const oi::Json w2 = e.value("iris_px", oi::Json()); w2.is_number()) pe.start_iris_px = w2.get<double>();
      pe.iris_from = e.value("iris_from", std::string());
      for (const auto& q : e.value("iris_points", oi::Json::array())) {
        pe.iris_points.emplace_back(static_cast<float>(q[0].get<double>()), static_cast<float>(q[1].get<double>()));
      }
      const oi::Json rig = e.value("rig", oi::Json::object());
      pe.rig = {rig.value("azimuth", 0.0), rig.value("elevation", 0.0), rig.value("roll", 0.0)};
      pe.start = e.value("start", oi::Json::object());
      pe.from = e.value("from", std::string());
      pe.start_corners = e.value("corners", oi::Json());
      placing_start_again(pe);
      placing_.eyes.push_back(std::move(pe));
    }
  }

  void placing_start_again(PlacingEye& e) {
    const oi::Json& s = e.start;
    if (const oi::Json c = s.value("center", oi::Json()); c.is_array() && c.size() == 2) {
      e.cx = c[0].get<double>();
      e.cy = c[1].get<double>();
    }
    e.mm_per_px = s.value("mm_per_px", 0.07);
    e.shape = oi::EyeShape{};
    (void)oi::eye_shape_from_json(s.value("shape", oi::Json()), e.shape);  // the model in effect's, or the default's
    if (const oi::Json k = s.value("kappa_deg", oi::Json()); k.is_array() && k.size() == 2) {
      e.kappa_h = k[0].get<double>();
      e.kappa_v = k[1].get<double>();
    }
    e.iris_px = e.start_iris_px;
    e.iris_set = false;
    e.view_x = e.cx;
    e.view_y = e.cy;
    e.corners = false;
    e.inner_x = e.inner_y = e.outer_x = e.outer_y = NAN;
    const oi::Json& k = e.start_corners;
    if (k.is_object() && k.contains("inner") && k.contains("outer") && k["inner"].size() == 2 && k["outer"].size() == 2) {
      e.inner_x = k["inner"][0].get<double>();
      e.inner_y = k["inner"][1].get<double>();
      e.outer_x = k["outer"][0].get<double>();
      e.outer_y = k["outer"][1].get<double>();
      e.corners = true;
      e.corners_from = k.value("from", std::string());
      // Corners beyond the image: zoomed out to show them, around the eye's region.
      const double hw = e.region.width / 2.0, hh = e.region.height / 2.0;
      if (hw > 0 && hh > 0) {
        const double mx = e.region.x + hw, my = e.region.y + hh;
        double need = 1.0;
        for (const double x : {e.inner_x, e.outer_x}) need = std::max(need, (std::abs(x - mx) + 12) / hw);
        for (const double y : {e.inner_y, e.outer_y}) need = std::max(need, (std::abs(y - my) + 12) / hh);
        e.zoom = static_cast<float>(std::max(0.5, 1.0 / need));
      }
    }
  }

  /// The globe moved by (dx, dy) px, its corners with it.
  static void placing_move(PlacingEye& e, double dx, double dy) {
    e.cx += dx;
    e.cy += dy;
    if (!e.corners) return;
    e.inner_x += dx;
    e.inner_y += dy;
    e.outer_x += dx;
    e.outer_y += dy;
  }
  /// The globe made the size the pixel size `mm_per_px` gives it, its corners as far from its center
  /// in proportion.
  /// The iris's true width the globe is drawn with: as previewed (what shows the iris as it looks through the eye placed), else the subject's expected one.
  static double placing_iris_mm(const PlacingEye& e) { return std::isfinite(e.shown_iris_mm) ? e.shown_iris_mm : e.iris_mm; }

  /// The globe's radius now, mm: the sphere through the limbus (oi::EyeShape::globe_radius_mm), as drawn.
  static double placing_globe_radius(const PlacingEye& e) {
    const double iris_mm = placing_iris_mm(e);
    return iris_mm > 0 ? oi::eye_outline(e.shape, iris_mm).globe_radius_mm : NAN;
  }

  /// Sizes the globe: its radius `radius_mm`, the cornea's center following (EyeShape::with_globe_radius: the globe's radius is the eye's size), the iris's true
  /// width as it is. Not the pixel size: with the iris's width in the image set, an eye moved nearer or farther is drawn with the same iris, and the globe round
  /// it with the same width (the cornea's shape ties the two), so sizing by the pixel size changed nothing the hand could see (the PI, 2026-11-25: "something is
  /// pinning the globe size").
  static void placing_set_globe_radius(PlacingEye& e, double radius_mm) {
    const double iris_mm = placing_iris_mm(e);
    if (iris_mm > 0) e.shape = e.shape.with_globe_radius(iris_mm, radius_mm);
  }

  /// What's placed, as calibration.place takes it: the eye model as placed, with how wide the iris
  /// looks when that's known or set.
  [[nodiscard]] oi::Json placed_json() const {
    oi::Json placed = {{"zero", placing_.zero}};
    for (const auto& e : placing_.eyes) {
      placed[e.key] = {{"center", {e.cx, e.cy}},
                       {"mm_per_px", e.mm_per_px},
                       {"shape", oi::eye_shape_json(e.shape)},
                       {"kappa_deg", {e.kappa_h, e.kappa_v}}};
      if (std::isfinite(e.iris_px)) placed[e.key]["iris_px"] = e.iris_px;
      if (e.corners) placed[e.key]["corners"] = {{"inner", {e.inner_x, e.inner_y}}, {"outer", {e.outer_x, e.outer_y}}};
    }
    return placed;
  }

  /// The pupil of the frames coming in, for an eye placed by hand (following the video).
  static bool live_pupil(const PlacingEye& e, const oi::SampleRef& sample, double& px, double& py) {
    if (!sample) return false;
    const int view = sample->layout().view_of(e.key == "left" ? oi::Eye::Left : oi::Eye::Right);
    if (view < 0) return false;
    const auto pc = sample->read<oi::out::PupilCenter>(view);
    if (!pc.good()) return false;
    px = pc->center.x;
    py = pc->center.y;
    return true;
  }

  /// Asks how what's placed shows (calibration.preview) when it changes, one request at a time: each
  /// eye as Apply would place it and its turn by the pupil, drawn here as the eye mark draws it.
  void preview_placing(const oi::SampleRef& sample) {
    if (placing_.previewing || placing_.eyes.empty()) return;
    oi::Json placed = placed_json();
    if (placing_.follow) {  // turned by the pupil of the frames coming in
      for (const auto& e : placing_.eyes) {
        double px = NAN, py = NAN;
        if (live_pupil(e, sample, px, py)) placed[e.key]["pupil"] = {px, py};
      }
    }
    std::string ask = placed.dump();
    if (ask == placing_.previewed) return;
    placing_.previewed = std::move(ask);
    placing_.previewing = true;
    const std::uint64_t frame = placing_.frame;
    client_->run("calibration.preview", {{"placed", placed}}, [this, frame](const oi::Client::Reply& r) {
      if (placing_.frame != frame) return;  // another frame held since
      placing_.previewing = false;
      for (auto& e : placing_.eyes) {
        e.shown = e.turned = false;
        e.shown_iris_mm = NAN;
        e.why = r.ok ? "" : r.error;
        if (!r.ok) continue;
        try {
        const oi::Json shown = r.result.value("eyes", oi::Json::object()).value(e.key, oi::Json::object());
        e.why = shown.value("why", std::string());
        oi::Eye3D eye;
        if (!shown.contains("eye") || !oi::eye_3d_from_model(shown["eye"], eye)) continue;
        e.shown_iris_mm = eye.iris_mm;
        oi::Quaternion q = oi::kNoTurn;
        if (const oi::Json o = shown.value("orientation", oi::Json()); o.is_array() && o.size() == 4) {
          q = {.w = o[0].get<double>(), .x = o[1].get<double>(), .y = o[2].get<double>(), .z = o[3].get<double>()};
          e.turned = true;
        }
        e.shown = oi::eye_in_image(eye, q, e.drawn);
        if (!e.shown && e.why.empty()) e.why = "it doesn't show through the camera";
        } catch (const oi::Json::exception& ex) {  // a reply not shaped as calibration.preview says: shown, with the reply
          e.why = std::string("calibration.preview gave a reply that can't be read: ") + ex.what();
          oi::log_error("app", e.why + " (reply: " + r.result.dump().substr(0, 2000) + ")");
        }
      }
    });
  }

  /// The view that replaces the gaze field while a procedure is placed by hand: each eye's image of
  /// the frame held, large, with the eye model drawn on it to drag into place.
  void draw_placing(const oi::Json& status, const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    fetch_placing(status);
    preview_placing(sample);
    ImGui::PushFont(ui::fonts().title);
    ImGui::Text("Calibrate by hand");
    ImGui::PopFont();
    ImGui::PushTextWrapPos(0);
    ui::caption("Frame %llu, held. Drag the globe's center (+) and its edge until the eye model matches the eye: its "
                "size, its roundness and tilt where the globe's center is (an eye turned away from the camera shows it "
                "best). The circle about the pupil is how wide the iris looks, white to white: found on the frame when "
                "its edge shows (the dots), else drag the circle's edge to the iris; the globe's size then sets the "
                "iris's true width (PLUGINS-SPEC 8.13). The eye's shape and kappa are the eye model in effect's, else "
                "the typical eye's: no frame shows them by eye (Advanced shows them, to type in). The eye's corners (the squares) move with the globe, where every eye has them until "
                "they're moved: drag them to where the lids meet, beyond the image's edge when they're out of it (zoom "
                "out to reach them). Scroll to zoom; the arrow keys move the globe a pixel.",
                static_cast<unsigned long long>(placing_.frame));
    if (!placing_.error.empty()) ImGui::TextColored(col::vec(col::kWarn), "%s", placing_.error.c_str());
    if (placing_.eyes.empty() && placing_.error.empty()) ui::caption("No eye to place on this frame.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float gap = 16;
    const float line = ImGui::GetFrameHeightWithSpacing();
    const int n = std::max<int>(1, static_cast<int>(placing_.eyes.size()));
    const float w = (avail.x - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
    const float side = std::max(120.0f, std::min(w, avail.y - line * 9.5f));
    for (std::size_t k = 0; k < placing_.eyes.size(); ++k) {
      if (k > 0) ImGui::SameLine(0, gap);
      ImGui::BeginGroup();
      ImGui::PushID(static_cast<int>(k));
      draw_placing_eye(placing_.eyes[k], side, w, frames, sample);
      ImGui::PopID();
      ImGui::EndGroup();
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    if (ui::toggle("zero", placing_.zero)) placing_.zero = !placing_.zero;
    ImGui::SameLine();
    ImGui::Text("The subject looks at the zero position on this frame");
    if (ImGui::IsItemHovered()) {
      ui::tooltip("Then the zero is right: the camera's direction from each eye is set so this frame reads straight "
                  "ahead, and this frame's images are kept with the calibration. Without it, the zero is where the rig "
                  "puts the camera; one target afterwards corrects it.");
    }
    if (ui::toggle("follow", placing_.follow)) placing_.follow = !placing_.follow;
    ImGui::SameLine();
    ImGui::Text("Follow the video");
    if (ImGui::IsItemHovered()) {
      ui::tooltip("Draws the same model on the frames coming in, each frame's pupil turning it: a placement that's right "
                  "fits every frame, not only the one held. What's placed doesn't change.");
    }
    if (ui::toggle("advanced", placing_.advanced)) placing_.advanced = !placing_.advanced;
    ImGui::SameLine();
    ImGui::Text("Advanced: the eye's shape and kappa, typed in");
    if (ImGui::IsItemHovered()) {
      ui::tooltip("The model's other numbers, under each eye: the eye's size (the pupil's distance), the cornea's center, kappa. "
                  "None of them shows on a frame by eye; they're the eye model in effect's, else the typical eye's. For "
                  "when they're known from elsewhere.");
    }
  }

  /// One eye's image with the model drawn on it, dragged into place, and its numbers under it.
  void draw_placing_eye(PlacingEye& e, float side, float width, const std::vector<oi::FrameRef>& frames,
                        const oi::SampleRef& sample) {
    // The image: the frame held, or the frames coming in when following the video.
    ImTextureID tex{};
    oi::Rect roi;
    double px = e.pupil_x, py = e.pupil_y;
    bool live = false;
    if (placing_.follow && e.camera >= 0 && static_cast<std::size_t>(e.camera) < frames.size() &&
        frames[static_cast<std::size_t>(e.camera)]) {
      const oi::Frame& f = *frames[static_cast<std::size_t>(e.camera)];
      if (textures_.size() < frames.size()) textures_.resize(frames.size());
      textures_[static_cast<std::size_t>(e.camera)].update(f);
      tex = textures_[static_cast<std::size_t>(e.camera)].im();
      roi = f.info().roi;
      live = true;
      px = py = NAN;
      if (sample) {
        const oi::Eye eye = e.key == "left" ? oi::Eye::Left : oi::Eye::Right;
        const int view = sample->layout().view_of(eye);
        if (view >= 0) {
          if (const auto pc = sample->read<oi::out::PupilCenter>(view); pc.good()) {
            px = pc->center.x;
            py = pc->center.y;
          }
        }
      }
    } else {
      const auto it = placing_.images.find(e.camera);
      if (it == placing_.images.end()) {
        ui::caption("No image of the %s eye.", e.key.c_str());
        return;
      }
      tex = it->second.texture.im();
      roi = it->second.roi;
    }
    // What's shown: the eye's region, zoomed around where the globe was when zooming.
    const oi::Rect region = e.region.empty() ? roi : e.region;
    // Zoomed in, the view stays within the region; zoomed out (below 1), it shows around it too, to
    // reach corners beyond the image's edge.
    const double vw = region.width / e.zoom, vh = region.height / e.zoom;
    const double x0 = e.zoom >= 1 ? std::clamp(e.view_x - vw / 2, static_cast<double>(region.x), region.x + region.width - vw)
                                  : region.x + region.width / 2.0 - vw / 2;
    const double y0 = e.zoom >= 1 ? std::clamp(e.view_y - vh / 2, static_cast<double>(region.y), region.y + region.height - vh)
                                  : region.y + region.height / 2.0 - vh / 2;
    const float scale = static_cast<float>(side / std::max(vw, vh));
    const ImVec2 size(static_cast<float>(vw) * scale, static_cast<float>(vh) * scale);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    auto to_screen = [&](double x, double y) {
      // +0.5: pixel centers are at integer coordinates (SPEC 9.1).
      return ImVec2(p0.x + static_cast<float>((x - x0 + 0.5) * scale), p0.y + static_cast<float>((y - y0 + 0.5) * scale));
    };
    auto to_sensor = [&](ImVec2 s, double& x, double& y) {
      x = (s.x - p0.x) / scale + x0 - 0.5;
      y = (s.y - p0.y) / scale + y0 - 0.5;
    };
    ImGui::InvisibleButton("##eye", size);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // The image where it is in the view (beyond it, dark), clipped to the view.
    dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
    dl->AddRectFilled(p0, ImVec2(p0.x + size.x, p0.y + size.y), IM_COL32(20, 20, 24, 255));
    dl->AddImage(tex, to_screen(roi.x - 0.5, roi.y - 0.5), to_screen(roi.x + roi.width - 0.5, roi.y + roi.height - 0.5));
    dl->PopClipRect();
    // The iris and the globe follow the subject's iris width, set here or in Models in effect (PLUGINS-SPEC 8.13).
    e.iris_mm = oi::kTypicalIrisMm;  // the width assumed (PLUGINS-SPEC 8.13)
    const bool has_pupil = !std::isnan(px) && !std::isnan(py);
    const ImVec2 c = to_screen(e.cx, e.cy);
    // The model as the eye mark draws it live, placed as Apply would place it (calibration.preview;
    // the PI: "just use the same display"): the globe's outline is the edge to drag.
    const oi::Ellipse globe = e.shown ? e.drawn.globe : oi::Ellipse{};
    const bool has_globe = !std::isnan(globe.center.x) && globe.major > 0 && globe.minor > 0;
    // How far (x, y) is from the globe's outline's center, and the outline from it that way (px).
    auto from_globe = [&](double x, double y, double& r_point, double& r_edge) {
      const double a = (std::isnan(globe.angle) ? 0.0 : globe.angle) * oi::kRadPerDeg;
      const double dx = x - globe.center.x, dy = y - globe.center.y;
      const double u = dx * std::cos(a) + dy * std::sin(a), v = -dx * std::sin(a) + dy * std::cos(a);
      const double t = std::atan2(v / (0.5 * globe.minor), u / (0.5 * globe.major));
      r_point = std::hypot(u, v);
      r_edge = std::hypot(0.5 * globe.major * std::cos(t), 0.5 * globe.minor * std::sin(t));
    };
    // How wide the iris looks: a circle about the pupil's center (the PI: "based only pupil center ...
    // No distortion"), as wide as found or set; not known, as wide as the iris drawn on the eye model,
    // faint, a hint to drag to the iris. Its edge sizes it, in proportion to how far the mouse is from
    // the pupil.
    const double iris_hint = e.shown ? e.drawn.iris.major : NAN;
    const double iris_w = std::isfinite(e.iris_px) ? e.iris_px : iris_hint;
    const bool has_iris = has_pupil && std::isfinite(iris_w) && iris_w > 0;
    // What the mouse takes when pressed: the iris's circle's edge, the center, the globe's
    // edge; anywhere else moves the globe too.
    const ImGuiIO& io = ImGui::GetIO();
    bool took_iris = false;
    if (ImGui::IsItemActivated() && has_iris) {
      double mx = 0, my = 0;
      to_sensor(io.MousePos, mx, my);
      const double r = std::hypot(mx - px, my - py);
      if (std::abs(r - iris_w / 2) * scale < 6) {
        e.drag = 6;
        e.press_iris = iris_w;
        e.press_cx = px;
        e.press_cy = py;
        e.press_r = r;
        took_iris = true;
      }
    }
    if (!took_iris && ImGui::IsItemActivated()) {
      const ImVec2 m = io.MousePos;
      double mx = 0, my = 0, r_point = 0, r_edge = 0;
      to_sensor(m, mx, my);
      if (has_globe) from_globe(mx, my, r_point, r_edge);
      const float to_c = std::hypot(m.x - c.x, m.y - c.y);
      const float to_edge = has_globe ? static_cast<float>(std::abs(r_point - r_edge)) * scale : 1e9f;
      e.drag = to_c < 10 ? 1 : to_edge < 8 ? 2 : 1;
      if (e.drag == 2) {
        e.press_globe_mm = placing_globe_radius(e);
        e.press_r = r_point;
        e.press_cx = globe.center.x;
        e.press_cy = globe.center.y;
      }
      if (e.corners) {
        const ImVec2 ci = to_screen(e.inner_x, e.inner_y), co = to_screen(e.outer_x, e.outer_y);
        if (std::hypot(m.x - ci.x, m.y - ci.y) < 9) e.drag = 4;
        if (std::hypot(m.x - co.x, m.y - co.y) < 9) e.drag = 5;
      }
    }
    if (active && e.drag != 0) {
      double mx = 0, my = 0;
      to_sensor(io.MousePos, mx, my);
      if (e.drag == 6) {
        const double r = std::hypot(mx - e.press_cx, my - e.press_cy);
        if (r > 2 && e.press_r > 2) {
          e.iris_px = std::clamp(e.press_iris * r / e.press_r, 4.0, 4000.0);
          e.iris_set = true;
        }
      } else if (e.drag == 1) {
        placing_move(e, io.MouseDelta.x / scale, io.MouseDelta.y / scale);
      } else if (e.drag == 2) {
        // The globe's radius, in proportion to how far the mouse is from where the outline's center was when taken.
        const double r = std::hypot(mx - e.press_cx, my - e.press_cy);
        if (r > 2 && e.press_r > 0 && e.press_globe_mm > 0) placing_set_globe_radius(e, e.press_globe_mm * r / e.press_r);
      } else if (e.drag == 4 || e.drag == 5) {
        (e.drag == 4 ? e.inner_x : e.outer_x) = mx;
        (e.drag == 4 ? e.inner_y : e.outer_y) = my;
      }
    }
    if (!active) e.drag = 0;
    if (hovered && io.MouseWheel != 0) {
      e.zoom = std::clamp(e.zoom * std::pow(1.25f, io.MouseWheel), 0.5f, 8.0f);
      e.view_x = e.cx;
      e.view_y = e.cy;
    }
    if (hovered && !io.WantTextInput) {
      const double step = io.KeyShift ? 0.2 : 1.0;
      if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) placing_move(e, -step, 0);
      if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) placing_move(e, step, 0);
      if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) placing_move(e, 0, -step);
      if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) placing_move(e, 0, step);
    }
    // The model, as the component's eye mark draws it (its color and grid); then what the hand
    // holds: the center, the edge while taken; the pupil and the glints found; the
    // corners. Everything, past the image too (the PI: "in calibrate keep everything! we need to see
    // the corners").
    dl->PushClipRect(p0, ImVec2(p0.x + size.x, p0.y + size.y), true);
    if (e.shown) {
      ImageMap map;
      map.to_screen = to_screen;
      map.scale = scale;
      map.corner = p0;
      map.notes = false;
      if (const oi::Json* entry = catalog_entry(placing_.component); entry && entry->contains("overlay")) {
        for (const auto& m : (*entry)["overlay"]) {
          if (m.value("mark", "") == "eye") draw_eye_model(dl, map, e.drawn, e.turned, mark_color(m), m.value("step", 15.0));
        }
      }
    }
    const ImU32 line = e.color;
    // The iris's edge found (dots), and the circle about the pupil: solid when its width is known or
    // set, faint while it's only the eye model's hint.
    for (const ImVec2& q : e.iris_points) dl->AddCircleFilled(to_screen(q.x, q.y), 1.6f, col::alpha(line, 170), 8);
    if (has_iris) {
      const bool known = std::isfinite(e.iris_px);
      dl->AddCircle(to_screen(px, py), static_cast<float>(iris_w * 0.5) * scale,
                    e.drag == 6 ? col::kText : known ? line : col::alpha(line, 90), 96, known ? 2.0f : 1.0f);
    }
    // The globe's center, the + to drag (the live overlay has no center: the PI, "not useful").
    dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), e.drag == 1 ? col::kText : line, 1.5f);
    dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), e.drag == 1 ? col::kText : line, 1.5f);
    if (e.drag == 1) dl->AddCircle(c, 9, col::kText, 16, 1.5f);
    if (e.drag == 2 && has_globe) {
      dl->AddEllipse(to_screen(globe.center.x, globe.center.y),
                     ImVec2(static_cast<float>(globe.major * 0.5) * scale, static_cast<float>(globe.minor * 0.5) * scale), col::kText,
                     static_cast<float>(globe.angle * oi::kRadPerDeg), 96, 2.0f);
    }
    if (has_pupil) {
      const ImVec2 p = to_screen(px, py);
      dl->AddLine(ImVec2(p.x - 4, p.y), ImVec2(p.x + 4, p.y), col::kText, 1.5f);
      dl->AddLine(ImVec2(p.x, p.y - 4), ImVec2(p.x, p.y + 4), col::kText, 1.5f);
    }
    if (!live) {
      for (const ImVec2& g : e.glints) dl->AddCircle(to_screen(g.x, g.y), 4, col::kWarn, 12, 1.5f);
    }
    if (e.corners) {  // the eye's corners, for the eyelids: squares, joined by a faint line
      const ImVec2 ci = to_screen(e.inner_x, e.inner_y), co = to_screen(e.outer_x, e.outer_y);
      dl->AddLine(ci, co, col::alpha(e.color, 90), 1);
      for (const auto& [q, which, name] : {std::tuple{ci, 4, "inner"}, std::tuple{co, 5, "outer"}}) {
        const ImU32 cc = e.drag == which ? col::kText : line;
        dl->AddRect(ImVec2(q.x - 5, q.y - 5), ImVec2(q.x + 5, q.y + 5), cc, 0, 0, 2);
        dl->AddText(ImVec2(q.x + 8, q.y - 7), cc, name);
      }
    }
    char label[64];
    std::snprintf(label, sizeof label, "%s eye%s", e.key == "left" ? "Left" : "Right", live ? " · following the video" : "");
    dl->AddText(ImVec2(p0.x + 8, p0.y + 6), col::kText, label);
    if (!e.why.empty()) dl->AddText(ImVec2(p0.x + 8, p0.y + 24), col::kWarn, e.why.c_str());
    dl->PopClipRect();
    if (hovered && e.drag == 0) {
      ui::tooltip("Drag the + to move the globe, its edge to size it, the circle about the pupil to size the iris, the "
                  "squares to the eye's corners. Scroll to zoom (out, to reach corners beyond the "
                  "image).");
    }

    // Its numbers, typed in too.
    ImGui::PushItemWidth(std::min(width, size.x) * 0.55f);
    double xy[2] = {e.cx, e.cy};
    if (ImGui::DragScalarN("Globe's center, px", ImGuiDataType_Double, xy, 2, 0.25f, nullptr, nullptr, "%.1f")) {
      e.cx = xy[0];
      e.cy = xy[1];
    }
    // The globe's size: how wide it's drawn, what its edge drags; typed in, it's sized as dragging its
    // edge there would: its radius, the cornea's center following.
    if (has_globe) {
      double across = globe.major;
      const double across_min = 4.0, across_max = 1e5;
      if (ImGui::DragScalar("Globe's width in the image, px", ImGuiDataType_Double, &across, 0.5f, &across_min, &across_max,
                            "%.1f") &&
          across > 0 && globe.major > 0) {
        placing_set_globe_radius(e, placing_globe_radius(e) * across / globe.major);
      }
    } else {
      ui::caption("The globe isn't drawn yet.");
    }
    if (ImGui::IsItemHovered()) {
      const double iris_mm = placing_iris_mm(e);
      ui::tooltip("The globe's size, as its edge drags it: how wide it's drawn. It sets the globe's radius (%.1f mm across now, for an iris "
                  "%.1f mm wide: %s), and the cornea's center follows it, so the globe through the iris's edge is that size; "
                  "the iris's width in the image and the eye's distance stay as they are.",
                  2 * oi::eye_outline(e.shape, iris_mm).globe_radius_mm, iris_mm,
                  std::isfinite(e.iris_px) ? "what shows the iris as it looks" : "the typical width");
    }
    // How wide the iris looks, typed in too.
    double iris = std::isfinite(e.iris_px) ? e.iris_px : (std::isfinite(iris_hint) ? iris_hint : 0.0);
    const double iris_lo = 4.0, iris_hi = 4000.0;
    if (ImGui::DragScalar("Iris width in the image, px", ImGuiDataType_Double, &iris, 0.1f, &iris_lo, &iris_hi, "%.1f",
                          ImGuiSliderFlags_AlwaysClamp)) {
      e.iris_px = iris;
      e.iris_set = true;
    }
    if (ImGui::IsItemHovered()) {
      ui::tooltip("How wide the iris looks, white to white (the limbus), the circle about the pupil: the truth about the iris "
                  "in the image, which the fits keep; its true width is what shows it through the globe placed.");
    }
    if (e.corners) {
      double in[2] = {e.inner_x, e.inner_y}, outc[2] = {e.outer_x, e.outer_y};
      if (ImGui::DragScalarN("Inner corner, px", ImGuiDataType_Double, in, 2, 0.25f, nullptr, nullptr, "%.1f")) {
        e.inner_x = in[0];
        e.inner_y = in[1];
      }
      if (ImGui::DragScalarN("Outer corner, px", ImGuiDataType_Double, outc, 2, 0.25f, nullptr, nullptr, "%.1f")) {
        e.outer_x = outc[0];
        e.outer_y = outc[1];
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip("Where the lids meet, toward the nose and away from it: the lids on the eye model go through them "
                    "(PLUGINS-SPEC 24.10). Beyond the image's edge when they're out of it.");
      }
    }
    // The model's other numbers (the PI: "Maybe an advanced toggle could let you see all the other
    // parameters of the model in case someone did have the info and wanted to enter it by hand. but it
    // will not be the normal use"): the eye's shape and kappa, the eye model in effect's, else the
    // typical eye's; none of them shows on a frame by eye.
    if (placing_.advanced) {
      double pupil_mm = e.shape.pupil_distance_mm;
      const oi::EyePopulation& population = oi::population_of(*client_->settings()->snapshot());  // its eye's size sets the range
      const double pupil_min = oi::EyeShape::kMinPupilShare * population.radius_mm, pupil_max = oi::EyeShape::kMaxPupilShare * population.radius_mm;
      if (ImGui::DragScalar("Pupil's distance, mm", ImGuiDataType_Double, &pupil_mm, 0.02f, &pupil_min, &pupil_max, "%.2f")) {
        e.shape = e.shape.scaled_to(pupil_mm);  // the eye's size: the cornea follows
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip("From the center of rotation to the pupil seen through the cornea: the eye's size, %.1f mm in a typical "
                    "eye. The cornea follows in proportion.",
                    population.shape().pupil_distance_mm);
      }
      double cornea = e.shape.cornea_offset_mm;
      const double cornea_min = e.shape.min_cornea_offset_mm(), cornea_max = e.shape.max_cornea_offset_mm();
      if (ImGui::DragScalar("Cornea's center, mm", ImGuiDataType_Double, &cornea, 0.02f, &cornea_min, &cornea_max, "%.2f")) {
        e.shape.cornea_offset_mm = std::clamp(cornea, cornea_min, cornea_max);
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip("From the center of rotation to the cornea's sphere's center: %.1f mm in a typical eye of this size. The "
                    "globe is the sphere through the limbus, which the cornea carries: it grows as the cornea comes forward.",
                    oi::EyeShape{}.scaled_to(e.shape.pupil_distance_mm).cornea_offset_mm);
      }
      double kappa[2] = {e.kappa_h, e.kappa_v};
      if (ImGui::DragScalarN("Kappa, deg", ImGuiDataType_Double, kappa, 2, 0.05f, nullptr, nullptr, "%.1f")) {
        e.kappa_h = kappa[0];
        e.kappa_v = kappa[1];
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip("The line of sight minus the pupil's axis, horizontal and vertical: typically 5° toward the nose.");
      }
    }
    ImGui::PopItemWidth();
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(width, size.x));
    {
      const std::string from = e.iris_set ? "set here"
                               : !e.iris_from.empty() ? e.iris_from
                                                      : "not known: drag the circle to the iris, or leave it to the typical width";
      if (std::isfinite(e.iris_px) && std::isfinite(e.shown_iris_mm)) {
        ui::caption("The iris %.1f px wide (%s): %.2f mm through this globe (%.1f mm expected).", e.iris_px, from.c_str(),
                    e.shown_iris_mm, e.iris_mm);
      } else {
        ui::caption("The iris: %s.", from.c_str());
      }
    }
    if (placing_.zero) {
      ui::caption("This frame is the zero: the camera's direction from the eye is set from it.");
    } else if (has_pupil) {
      oi::EyeGeometry g;
      g.center_x = e.cx;
      g.center_y = e.cy;
      g.gain = e.shape.pupil_distance_mm / e.mm_per_px;
      g.camera = e.rig;
      g.kappa_h = e.kappa_h;
      g.kappa_v = e.kappa_v;
      double h = 0, v = 0;
      if (oi::eye_unproject(g, px, py, h, v)) {
        ui::caption("Looking %.1f° %s, %.1f° %s %s, with the rig's camera.", std::abs(h), h >= 0 ? "right" : "left", std::abs(v),
                    v >= 0 ? "up" : "down", live ? "now" : "on this frame");
      }
    }
    ui::caption("Started from %s.", e.from.c_str());
    if (e.corners) {
      ui::caption("The corners from %s.", e.corners_from.c_str());
    } else {
      ui::caption("The corners can't be shown here: the eye model keeps its own, or the typical ones.");
    }
    ImGui::PopTextWrapPos();
    if (ui::icon_button("start", Icon::Reset, "Start again", Tone::Ghost)) placing_start_again(e);
  }

  /// The last calibration's frames, as its fit puts them, with the gaze live (the PI: "I would like to see all the points that went
  /// into the calibration not just the mean"): fetched once a result, not in the status (fetched every frame). Hidden while a
  /// procedure runs, or once its models are replaced (draw_gaze_field).
  void refresh_gaze_points(const oi::Json& status) {
    const oi::Json result = status.value("result", oi::Json());
    const std::string result_time = result.is_object() ? result.value("time", std::string()) : std::string();
    if (result_time == gaze_points_time_) return;
    gaze_points_time_ = result_time;
    gaze_points_ = oi::Json::array();
    if (result_time.empty()) return;
    const oi::Json points = client_->call("calibration.points");
    if (points.value("time", std::string()) == result_time) {
      gaze_points_ = points.value("targets", oi::Json::array());
      gaze_signal_names_ = points.value("signal_points", std::vector<std::string>{});
    }
  }

  /// Whether the pupils' ranges in the images show under the eyes: while targets are shown (uncalibrated, it is what says the eyes go
  /// to the targets), and after a run, fitted or not (the PI: "even if it does not fit it would be nice to see the last results").
  bool pupils_shown(const oi::Json& status) const {
    const oi::Json result = status.value("result", oi::Json());
    const bool show_points = !status.value("active", false) && !gaze_points_.empty() && !result.contains("replaced");
    bool last_pupils = false;
    for (const auto& t : gaze_points_) last_pupils = last_pupils || t.contains("pupil") || t.contains("signal");
    return (status.value("active", false) && status.contains("at") && stats_.playback.empty()) || (show_points && last_pupils);
  }

  /// What the calibration fits on in each eye's camera image beside the targets' field, image pixels
  /// (y down): its points (Calibration::signal_points: the pupil, pupil − glint, P4 − P1, P1 and
  /// P4), one drawn, chosen above when there are several; each eye scaled to where that point has
  /// been, one scale for x and y. While a procedure shows its targets:
  /// every frame since it started faint, the last 0.3 s as a line, now as a dot. After it, fitted or
  /// not: the last run's frames (calibration.points), each target's median numbered. Uncalibrated,
  /// it's what shows the eyes went to the targets, and the targets' grid shows in it as each camera
  /// sees it: mirrored, rolled, squeezed.
  void draw_raw_pupils(const oi::Json& status, ImVec2 p0, float width, float height) {
    const bool live = status.value("active", false);
    struct Point {
      double x, y;
      bool recent;  // live: the last 0.3 s, joined by a line
    };
    struct Mark {
      double x, y;
      int number;       // the target's, from 1
      std::string place;  // where it was shown ("h,v"): a grid shown again has the same place's looks
    };
    std::vector<Point> points[2];
    std::vector<Mark> marks[2];
    static const char* const kKey[] = {"left", "right"};
    // What it fits on, as points in each eye's image (Calibration::signal_points): the pupil, or
    // pupil − glint, or P4 − P1 and the points it's from. One is drawn, chosen above the eyes.
    std::vector<std::string> names;
    if (live) {
      // The whole run so far (calibration.signal), the frames since the last ask added: every frame
      // here, a few times a second from an engine elsewhere.
      const double t_now = ImGui::GetTime();
      if (local() || t_now - signal_asked_ >= 0.1) {
        signal_asked_ = t_now;
        try {
          const oi::Json got = client_->call("calibration.signal", {{"run", signal_run_}, {"from", signal_t_.size()}});
          const auto run = got.value("run", std::uint64_t{0});
          if (run != signal_run_ || got.value("from", std::size_t{0}) != signal_t_.size()) {
            signal_run_ = run;
            signal_t_.clear();
            for (auto& v : signal_xy_) v.clear();
          }
          signal_names_ = got.value("names", std::vector<std::string>{});
          const std::size_t n = signal_names_.size() * 2;
          for (const auto& t : got.value("t", oi::Json::array())) signal_t_.push_back(t.get<double>());
          for (int e = 0; e < 2; ++e) {
            for (const auto& row : got.value(kKey[e], oi::Json::array())) {
              for (std::size_t k = 0; k < n; ++k) {
                const bool has = k < row.size() && row[k].is_number();
                signal_xy_[e].push_back(has ? row[k].get<double>() : NAN);
              }
            }
            signal_xy_[e].resize(signal_t_.size() * n, NAN);
          }
        } catch (const std::exception&) {
          // An engine without it, or gone a moment: nothing new this frame.
        }
      }
      names = signal_names_;
      const std::size_t n = names.size() * 2;
      const auto k = static_cast<std::size_t>(std::clamp(signal_shown_, 0, std::max(0, static_cast<int>(names.size()) - 1)));
      // Drawn: the last 0.3 s every frame, as a line; before, evenly thinned to some 20 000 dots.
      const std::size_t frames = signal_t_.size();
      const double recent = (frames > 0 ? signal_t_.back() : 0.0) - 0.3;  // in the set time
      const std::size_t stride = std::max<std::size_t>(1, frames / 20000);
      for (int e = 0; e < 2 && n > 0; ++e) {
        for (std::size_t i = 0; i < frames; ++i) {
          const bool is_recent = signal_t_[i] >= recent;
          // A blink's gap breaks the line: NaN kept, as a point that isn't drawn.
          if (is_recent || i % stride == 0) {
            points[e].push_back({signal_xy_[e][i * n + 2 * k], signal_xy_[e][i * n + 2 * k + 1], is_recent});
          }
        }
      }
    } else {
      // The last run's frames at each target: what it fits on (calibration.points' "signal"), or the
      // pupil from an engine that doesn't give it.
      names = gaze_signal_names_;
      bool own = !names.empty();
      for (const auto& t : gaze_points_) own = own && t.contains("signal");
      if (!own) names = {"pupil"};
      const auto k = static_cast<std::size_t>(std::clamp(signal_shown_, 0, static_cast<int>(names.size()) - 1));
      auto median = [](std::vector<double> v) {
        auto mid = v.begin() + static_cast<std::ptrdiff_t>(v.size() / 2);
        std::nth_element(v.begin(), mid, v.end());
        return *mid;
      };
      int number = 0;
      for (const auto& t : gaze_points_) {
        ++number;
        const oi::Json frames = t.value(own ? "signal" : "pupil", oi::Json::object());
        const std::size_t at = own ? 2 * k : 0;
        for (int e = 0; e < 2; ++e) {
          std::vector<double> xs, ys;
          for (const auto& q : frames.value(kKey[e], oi::Json::array())) {
            if (at + 1 >= q.size() || !q[at].is_number() || !q[at + 1].is_number()) continue;
            xs.push_back(q[at].get<double>());
            ys.push_back(q[at + 1].get<double>());
            points[e].push_back({xs.back(), ys.back(), false});
          }
          if (!xs.empty()) {
            const oi::Json where = t.value("at", oi::Json::array());
            char place[48] = "";
            if (where.is_array() && where.size() == 2) std::snprintf(place, sizeof place, "%.4f,%.4f", where[0].get<double>(), where[1].get<double>());
            marks[e].push_back({median(xs), median(ys), number, place});
          }
        }
      }
    }
    // Which point is drawn, when there are several (the first is what it fits on).
    float top = 0;
    const int shown = std::clamp(signal_shown_, 0, std::max(0, static_cast<int>(names.size()) - 1));
    if (names.size() > 1) {
      std::vector<const char*> labels;
      for (const auto& name : names) labels.push_back(name.c_str());
      int choice = shown;
      const ImVec2 back = ImGui::GetCursorScreenPos();
      ImGui::SetCursorScreenPos(p0);
      if (ui::segmented("##signal_points", labels.data(), static_cast<int>(labels.size()), &choice, 24)) signal_shown_ = choice;
      ImGui::SetCursorScreenPos(back);
      top = 30;
    }
    const std::string point_name = names.empty() ? std::string("pupil") : names[static_cast<std::size_t>(shown)];
    ImDrawList* dl = ImGui::GetWindowDrawList();
    static const char* const kName[] = {"Left", "Right"};
    const ImU32 kColor[] = {col::kLeft, col::kRight};
    const float gap = 8, box_h = (height - top - gap) * 0.5f, head_h = 22;
    for (int e = 0; e < 2; ++e) {
      const ImVec2 b0(p0.x, p0.y + top + static_cast<float>(e) * (box_h + gap));
      const ImVec2 b1(b0.x + width, b0.y + box_h);
      dl->AddRectFilled(b0, b1, col::kField, 6);
      // Where the pupil mostly was: 2 % trimmed at each end, so a stray point (a lid's edge, a
      // blink) doesn't squeeze the rest into a corner. Points outside are clipped.
      std::vector<double> xs, ys;
      for (const Point& p : points[e]) {
        if (std::isnan(p.x) || std::isnan(p.y)) continue;
        xs.push_back(p.x);
        ys.push_back(p.y);
      }
      double x0 = INFINITY, x1 = -INFINITY, y0 = INFINITY, y1 = -INFINITY;
      if (!xs.empty()) {
        const std::size_t lo = xs.size() / 50, hi = xs.size() - 1 - xs.size() / 50;
        auto nth = [](std::vector<double>& v, std::size_t k) {
          std::nth_element(v.begin(), v.begin() + static_cast<std::ptrdiff_t>(k), v.end());
          return v[k];
        };
        x0 = nth(xs, lo);
        x1 = nth(xs, hi);
        y0 = nth(ys, lo);
        y1 = nth(ys, hi);
      }
      char head[96];
      if (!(x1 >= x0)) {
        std::snprintf(head, sizeof head, "%s · no %s %s", kName[e], point_name.c_str(), live ? "yet" : "in the last run");
        dl->PushClipRect(b0, b1, true);
        dl->AddText(ImVec2(b0.x + 8, b0.y + 5), col::kTextDim, head);
        dl->PopClipRect();
        continue;
      }
      // One scale for both axes: where the pupil has been and a margin, at least 20 px across.
      const double s = std::min(width / (std::max(x1 - x0, 20.0) * 1.2), (box_h - head_h) / (std::max(y1 - y0, 20.0) * 1.2));
      const double cx = (x0 + x1) * 0.5, cy = (y0 + y1) * 0.5;
      const ImVec2 c((b0.x + b1.x) * 0.5f, b0.y + head_h + (box_h - head_h) * 0.5f);
      auto at = [&](double x, double y) {
        return ImVec2(c.x + static_cast<float>((x - cx) * s), c.y + static_cast<float>((y - cy) * s));
      };
      const ImU32 faint = (kColor[e] & 0x00FFFFFF) | (70u << 24), line = (kColor[e] & 0x00FFFFFF) | (210u << 24);
      dl->PushClipRect(b0, b1, true);
      ImVec2 prev(NAN, NAN), now(NAN, NAN);
      for (const Point& p : points[e]) {
        if (std::isnan(p.x) || std::isnan(p.y)) {
          prev = ImVec2(NAN, NAN);
          continue;
        }
        const ImVec2 q = at(p.x, p.y);
        if (p.recent) {
          if (!std::isnan(prev.x)) dl->AddLine(prev, q, line, 1.5f);
          prev = q;
        } else {
          dl->AddCircleFilled(q, 1.5f, faint);
        }
        now = q;
      }
      if (live && !std::isnan(now.x)) dl->AddCircleFilled(now, 5, kColor[e]);
      // A grid shown several times looks at each place several times: its numbers, once, beside the first look's ring.
      std::map<std::string, std::string> numbers;
      for (const Mark& m : marks[e]) numbers[m.place] += (numbers[m.place].empty() ? "" : ", ") + std::to_string(m.number);
      std::set<std::string> labelled;
      for (const Mark& m : marks[e]) {
        const ImVec2 q = at(m.x, m.y);
        dl->AddCircle(q, 6, kColor[e], 0, 1.5f);
        if (!labelled.insert(m.place).second) continue;
        dl->AddText(ImVec2(q.x + 7, q.y - 7), col::kText, numbers[m.place].c_str());
      }
      dl->PopClipRect();
      std::snprintf(head, sizeof head, "%s · %s · x %.0f–%.0f · y %.0f–%.0f px", kName[e], point_name.c_str(), x0, x1, y0, y1);
      dl->PushClipRect(b0, b1, true);  // the line stays in its box, whatever its length
      dl->AddText(ImVec2(b0.x + 8, b0.y + 5), col::kTextDim, head);
      dl->PopClipRect();
    }
    if (ImGui::IsMouseHoveringRect(ImVec2(p0.x, p0.y + top), ImVec2(p0.x + width, p0.y + height))) {
      ui::tooltip(live ? "What the calibration fits on (%s), in each eye's camera image (pixels, y down), uncalibrated: "
                         "every frame since the procedure started, the last 0.3 s as a line. The targets' grid shows here "
                         "as each camera sees it. The buttons above choose the point drawn."
                       : "What the calibration fits on (%s), in each eye's camera image (pixels, y down), on every frame "
                         "the last run collected, fitted or not; each target's median numbered, in the order shown. The "
                         "targets' grid as each camera saw it. The buttons above choose the point drawn.",
                  point_name.c_str());
    }
  }

  /// Where the eyes look, in degrees, over the targets of the gaze procedure: the targets as
  /// rings (the one shown filled), each eye's gaze with a short trail.
  /// The gaze field: the targets and each eye's gaze on them, live, with the eyes' images beside it,
  /// small as in Monitor, to see the pupil is found while the subject looks at the targets.
  /// A calibration's eye is good under this largest error, in degrees, and fair under the next; more is bad (the PI, 2026-12-02).
  static constexpr double kCalibrationGood = 1.0, kCalibrationFair = 2.0;

  void draw_gaze_field(const oi::Json& list, const oi::Json& status) {
    // The targets: the procedure running, or the first with several targets.
    std::vector<std::pair<double, double>> targets;
    for (const auto& p : list["calibrations"]) {
      for (const auto& proc : p["procedures"]) {
        const bool running = status.value("active", false) && status.value("component", "") == p.value("name", "") &&
                             status.value("procedure", "") == proc.value("id", "");
        if (proc["targets"].size() > 1 && (targets.empty() || running)) {
          targets.clear();
          for (const auto& t : proc["targets"]) targets.emplace_back(t[0].get<double>(), t[1].get<double>());
        }
      }
    }
    double extent = 10;
    for (const auto& [h, v] : targets) extent = std::max({extent, std::abs(h), std::abs(v)});
    extent *= 1.4;

    // The last 0.4 s of each eye's gaze, from the traces (in the set's time).
    const oi::Traces traces = client_->trace_last(0.4, 200);
    // Each eye's, and one for both eyes when the calibration gives that (a webcam network's).
    struct TrailPoint {
      float gaze_h[3];
      float gaze_v[3];
    };
    std::vector<TrailPoint> trail(traces.time.size(), TrailPoint{{NAN, NAN, NAN}, {NAN, NAN, NAN}});
    static const char* const kH[] = {"left_eye_angles_h", "right_eye_angles_h", "gaze_conjugate_angles_h"};
    static const char* const kV[] = {"left_eye_angles_v", "right_eye_angles_v", "gaze_conjugate_angles_v"};
    for (int e = 0; e < 3; ++e) {
      const auto* h = traces.column(kH[e]);
      const auto* v = traces.column(kV[e]);
      for (std::size_t i = 0; h && v && i < trail.size(); ++i) {
        trail[i].gaze_h[e] = (*h)[i];
        trail[i].gaze_v[e] = (*v)[i];
      }
    }
    bool has[3] = {false, false, false};
    for (const auto& p : trail) {
      for (int e = 0; e < 3; ++e) has[e] = has[e] || !std::isnan(p.gaze_h[e]);
    }
    const bool calibrated = has[0] || has[1] || has[2];
    const ImU32 kColor[] = {col::kLeft, col::kRight, col::kBoth};
    const oi::Json result = status.value("result", oi::Json());
    const bool show_points = !status.value("active", false) && !gaze_points_.empty() && !result.contains("replaced");
    // What the last calibration says of itself goes in a caption row of its own over the field, clipped to it: written over the field
    // it ran into what is beside it.
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const bool failed = !status.value("active", false) && result.is_object() && !result.value("ok", true) && !result.contains("replaced");
    const float caption_h = (show_points && result.value("ok", false)) || failed ? ImGui::GetTextLineHeight() * 2 + 4 : 0.0f;
    // One box: the field fills the tab's area, with the caption row at its top and the legend at its top right; the one box inside it is the
    // target screen, dashed.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + avail.x, p0.y + avail.y);
    const ImVec2 caption_at(p0.x + 12, p0.y + 8);
    const float caption_w = avail.x - 24;
    const float band = caption_h > 0 ? caption_h + 16 : 0.0f;  // the caption's room at the top
    const float side = std::max(100.0f, std::min(avail.x, avail.y - band) - 8);
    const ImVec2 c(p0.x + avail.x * 0.5f, p0.y + band + (avail.y - band) * 0.5f);
    // Fick angles from the point between the eyes (the targets', PLUGINS-SPEC 8.3) to the field.
    const float scale = side * 0.5f / static_cast<float>(extent);
    auto at = [&](double h, double v) { return ImVec2(c.x + static_cast<float>(h) * scale, c.y - static_cast<float>(v) * scale); };
    dl->AddRectFilled(p0, p1, col::kField, 6);
    if (failed) {
      dl->PushClipRect(p0, p1, true);
      dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), caption_at, col::kWarn, ("Not fitted: " + result.value("message", std::string())).c_str(), nullptr,
                  caption_w);
      dl->PopClipRect();
    }
    // The legend, inside the box.
    {
      static const char* const kWho[] = {"left", "right", "both"};
      float x = p1.x - 12;
      for (int e = 2; e >= 0; --e) {
        x -= ImGui::CalcTextSize(kWho[e]).x;
        dl->AddText(ImVec2(x, p0.y + 8), col::kTextDim, kWho[e]);
        x -= 14;
        dl->AddCircleFilled(ImVec2(x + 5, p0.y + 8 + ImGui::GetTextLineHeight() * 0.5f), 5, kColor[e]);
        x -= 14;
      }
    }
    // A grid every 5°, to the box's edges.
    const double reach_h = avail.x * 0.5 / scale, reach_v = std::max(avail.y - band, 1.0f) * 0.5 / scale;
    dl->PushClipRect(p0, p1, true);
    for (double g = -std::floor(reach_h / 5) * 5; g <= reach_h; g += 5) {
      dl->AddLine(ImVec2(at(g, 0).x, p0.y + band), ImVec2(at(g, 0).x, p1.y), g == 0 ? col::kTextFaint : col::kBorder);
    }
    for (double g = -std::floor(reach_v / 5) * 5; g <= reach_v; g += 5) {
      dl->AddLine(ImVec2(p0.x, at(0, g).y), ImVec2(p1.x, at(0, g).y), g == 0 ? col::kTextFaint : col::kBorder);
    }
    dl->PopClipRect();
    for (double g = -std::floor(extent / 5) * 5; g <= extent; g += 5) {
      if (g != 0 && std::fmod(std::abs(g), 10) == 0) {
        char lab[16];
        std::snprintf(lab, sizeof lab, "%+.0f°", g);
        dl->AddText(ImVec2(at(g, 0).x + 3, c.y + 2), col::kTextFaint, lab);
      }
    }
    // What the target screen can show, dashed: targets outside it can't be seen.
    {
      const TargetScreen scr = target_screen();
      if (scr.index >= 0) {
        // Its edges in Fick angles (PLUGINS-SPEC 8.3): the sides straight, the top and bottom lower
        // toward the corners. Clipped to the field.
        const double w = scr.half_w_mm, hh = scr.half_h_mm, d = scr.distance_mm;
        std::vector<ImVec2> edge;
        auto add = [&](double x, double y) {
          double h = 0, v = 0;
          oi::screen_to_fick(x, y, d, h, v);
          edge.push_back(at(std::clamp(h, -extent, extent), std::clamp(v, -extent, extent)));
        };
        constexpr int kSteps = 24;
        for (int i = 0; i <= kSteps; ++i) add(-w + 2 * w * i / kSteps, hh);    // top, left to right
        for (int i = 1; i <= kSteps; ++i) add(w, hh - 2 * hh * i / kSteps);    // right side, down
        for (int i = 1; i <= kSteps; ++i) add(w - 2 * w * i / kSteps, -hh);    // bottom, right to left
        for (int i = 1; i <= kSteps; ++i) add(-w, -hh + 2 * hh * i / kSteps);  // left side, up
        dashed_polyline(dl, edge, col::kTextFaint, 1.2f);
        const ImVec2 a = edge.front();
        dl->AddText(ui::fonts().small, ui::fonts().small->FontSize * ImGui::GetIO().FontGlobalScale, ImVec2(a.x + 4, a.y + 3),
                    col::kTextFaint, "the screen");
      }
    }
    // Targets.
    const bool active = status.value("active", false);
    const int shown = active ? status.value("target", -1) : -1;
    for (std::size_t i = 0; i < targets.size(); ++i) {
      const ImVec2 tp = at(targets[i].first, targets[i].second);
      if (static_cast<int>(i) == shown) {
        dl->AddCircleFilled(tp, 9, col::kAccent);
        dl->AddCircle(tp, 15, col::kAccent, 0, 1.5f);
      } else {
        dl->AddCircle(tp, 8, col::kTextDim, 0, 1.5f);
      }
    }
    // The estimated error beside each target (PLUGINS-SPEC 8.8.6), of the calibration in effect: the larger eye's, in degrees, from fits
    // that left it out; a star where it was scored by extrapolation. Not while a procedure shows its targets.
    if (!active) {
      for (const auto& m : list["models"]) {
        const oi::Json quality = m.value("quality", oi::Json::object());
        if (!quality.is_object() || !quality.contains("estimate") || !quality["estimate"].value("estimated", false)) continue;
        ImFont* small = ui::fonts().small;
        const float size = small->FontSize * ImGui::GetIO().FontGlobalScale;
        bool beyond = false;
        for (const auto& t : quality["estimate"].value("per_target", oi::Json::array())) {
          double worst = NAN;
          for (const char* k : {"left_deg", "right_deg", "both_deg"}) {
            if (t.contains(k) && t[k].is_number() && !(worst >= t[k].get<double>())) worst = t[k].get<double>();
          }
          if (std::isnan(worst)) continue;
          const bool star = t.value("extrapolated", false);
          beyond = beyond || star;
          char lab[24];
          std::snprintf(lab, sizeof lab, "%.2f\xC2\xB0%s", worst, star ? "*" : "");
          const ImVec2 tp = at(t.value("h", 0.0), t.value("v", 0.0));
          dl->AddText(small, size, ImVec2(tp.x - small->CalcTextSizeA(size, FLT_MAX, 0.0f, lab).x * 0.5f, tp.y + 11), col::kText, lab);
        }
        std::string foot = "Estimated error beside each target";
        if (beyond) foot += "; * extrapolated";
        dl->AddText(small, size, ImVec2(p0.x + 12, p1.y - size - 8), col::kTextFaint, foot.c_str());
        break;
      }
    }
    // Gaze, with a trail. Each eye's dot is where its line of sight meets the targets' screen, seen
    // from between the eyes as the targets are (PLUGINS-SPEC 8.12): an eye's own angles to a near
    // target differ from the target's (about 3° inward at 60 cm), but looking at it, its dot is on it.
    const oi::EyePlaces places = eyes_now(list);  // where the head is now
    const double distance = number(oi::kRigScreenDistance);
    // An eye's own angles where its line of sight meets the screen, as Fick angles from between the
    // eyes, the targets' (both eyes' are those already).
    auto from_between = [&](int e, double& gh, double& gv) {
      double x = 0, y = 0;
      if (e < oi::kEyeCount && oi::eye_to_screen(gh, gv, places[static_cast<std::size_t>(e)], distance, x, y)) {
        oi::screen_to_fick(x, y, distance, gh, gv);
      }
    };
    if (show_points) {
      // Every frame the last calibration collected, at its target, where its fit puts each eye's gaze;
      // and how far they are from their targets (each frame's distance, the median), each eye's.
      static const char* const kKey[] = {"left", "right", "both"};
      std::vector<double> off[3];
      double worst[3] = {NAN, NAN, NAN};  // each eye's largest error over the targets (each target's median distance)
      dl->PushClipRect(p0, p1, true);
      for (const auto& t : gaze_points_) {
        std::vector<double> here[3];
        const double th = t["at"][0].get<double>(), tv = t["at"][1].get<double>();
        for (int e = 0; e < 3; ++e) {
          for (const auto& q : t.value(kKey[e], oi::Json::array())) {
            double gh = q[0].get<double>(), gv = q[1].get<double>();
            from_between(e, gh, gv);
            dl->AddCircleFilled(at(gh, gv), 2.5f, (kColor[e] & 0x00FFFFFF) | (170u << 24));
            off[e].push_back(oi::fick_angle_between(th, tv, gh, gv));
            here[e].push_back(off[e].back());
          }
          if (!here[e].empty()) {
            auto m = here[e].begin() + static_cast<std::ptrdiff_t>(here[e].size() / 2);
            std::nth_element(here[e].begin(), m, here[e].end());
            if (!(worst[e] >= *m)) worst[e] = *m;
          }
        }
      }
      dl->PopClipRect();
      std::string said;
      char buf[64];
      std::size_t frames = 0;
      for (int e = 0; e < 3; ++e) {
        if (off[e].empty()) continue;
        frames = std::max(frames, off[e].size());
        auto mid = off[e].begin() + static_cast<std::ptrdiff_t>(off[e].size() / 2);
        std::nth_element(off[e].begin(), mid, off[e].end());
        std::snprintf(buf, sizeof buf, "%s %.2f°", kKey[e], *mid);
        said += (said.empty() ? "" : ", ") + std::string(buf);
      }
      std::snprintf(buf, sizeof buf, "%zu frames at %zu targets", frames, gaze_points_.size());
      // Not fitted: nothing to say here (the procedure's card says why; its frames are beside it).
      if (result.value("ok", false)) {
        (void)said;  // the median distances: the verdict and the drawer's result say it
        const std::string head = "Calibrated " + gaze_points_time_ + " · " + buf + ", each at its target as the fit puts it";
        // Good, fair or bad for each eye, from its largest error (the PI, 2026-12-02: under 1° good, under 2° fair, more bad): the
        // estimate's, on frames the fit left out, when there is one (the larger of the eye's errors at the targets, extrapolated ones
        // too); else the fit's own, each target's median.
        bool estimated = false;
        for (const auto& m : list["models"]) {
          const oi::Json quality = m.value("quality", oi::Json::object());
          if (!quality.is_object() || !quality.contains("estimate") || !quality["estimate"].value("estimated", false)) continue;
          double est[2] = {NAN, NAN};
          for (const auto& t : quality["estimate"].value("per_target", oi::Json::array())) {
            for (int e = 0; e < 2; ++e) {
              const char* k = e == 0 ? "left_deg" : "right_deg";
              if (t.contains(k) && t[k].is_number() && !(est[e] >= t[k].get<double>())) est[e] = t[k].get<double>();
            }
          }
          if (!std::isnan(est[0]) || !std::isnan(est[1])) {
            worst[0] = est[0];
            worst[1] = est[1];
            estimated = true;
          }
          break;
        }
        dl->PushClipRect(p0, p1, true);
        float x = caption_at.x;
        for (int e = 0; e < 2; ++e) {
          if (std::isnan(worst[e])) continue;
          const bool good = worst[e] < kCalibrationGood, fair = worst[e] < kCalibrationFair;
          char verdict[64];
          std::snprintf(verdict, sizeof verdict, "%s %s · max %.2f°", e == 0 ? "Left" : "Right", good ? "good" : fair ? "fair" : "bad", worst[e]);
          dl->AddCircleFilled(ImVec2(x + 5, caption_at.y + ImGui::GetTextLineHeight() * 0.5f), 5, kColor[e]);
          dl->AddText(ImVec2(x + 14, caption_at.y), good ? col::kGood : fair ? col::kWarn : col::kBad, verdict);
          x += ImGui::CalcTextSize(verdict).x + 34;
        }
        dl->AddText(ImVec2(x, caption_at.y), col::kTextFaint, estimated ? "on frames left out of the fit" : "on the fit's own targets");
        dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(caption_at.x, caption_at.y + ImGui::GetTextLineHeight() + 2), col::kTextDim,
                    head.c_str(), nullptr, caption_w);
        dl->PopClipRect();
      }
    }
    for (int e = 0; e < 3; ++e) {
      const ImU32 ec = kColor[e];
      ImVec2 prev(NAN, NAN);
      for (const auto& p : trail) {
        if (std::isnan(p.gaze_h[e]) || std::isnan(p.gaze_v[e])) {
          prev = ImVec2(NAN, NAN);
          continue;
        }
        double gh = p.gaze_h[e], gv = p.gaze_v[e];
        from_between(e, gh, gv);
        const ImVec2 q = at(std::clamp<double>(gh, -extent, extent), std::clamp<double>(gv, -extent, extent));
        if (std::isnan(q.x)) {
          prev = ImVec2(NAN, NAN);
          continue;
        }
        if (!std::isnan(prev.x)) dl->AddLine(prev, q, (ec & 0x00FFFFFF) | (110u << 24), 1.5f);
        prev = q;
      }
      if (!std::isnan(prev.x)) dl->AddCircleFilled(prev, 6, ec);
    }
    if (!calibrated && !show_points) {
      const char* msg = stats_.playback.empty() ? "Not calibrated: run a gaze procedure." : "Not calibrated at this point of the file.";
      const ImVec2 ts = ImGui::CalcTextSize(msg);
      (void)ts;
      dl->AddText(ImVec2(p0.x + 12, p0.y + band + 10), col::kTextDim, msg);
    }
    ImGui::Dummy(avail);
  }

  /// The screen the targets go on: the one chosen, or a screen other than this window's.
  struct TargetScreen {
    int index = -1;
    int count = 0;
    ImVec2 pos, size;
    ImVec2 pixels;                   ///< The display's resolution in pixels (its size in points times its scale).
    double width_mm = 0;
    const char* width_how = "";      ///< "typed", "reported by the display" or "assumed (0.25 mm a point)".
    double distance_mm = 600;
    double half_h_deg = 0, half_v_deg = 0;  // how far a target can be from the center, across its middle
    double half_w_mm = 0, half_h_mm = 0;    // where a target's center can be and still show, from the center
    /// Whether a target at Fick angles (h, v) shows whole (PLUGINS-SPEC 8.3: x = d·tan h, y = d·tan v / cos h).
    [[nodiscard]] bool shows(double h, double v) const {
      double x = 0, y = 0;
      return oi::fick_to_screen(h, v, distance_mm, x, y) && std::abs(x) <= half_w_mm && std::abs(y) <= half_h_mm;
    }
    bool same_as_window = false;
  };

  /// The screen the targets are shown on, as the rig has it (UI-SPEC 12): read here, set in Settings,
  /// Rig (the PI: "the options in the calibration about the monitor. Should really come from the rig").
  void draw_target_screen(const TargetScreen& screen) {
    ImGui::PushTextWrapPos(0);
    if (source_draws_targets()) {
      ui::caption("Drawn in the headset, on a flat plane straight ahead %.0f mm from the eyes: how far the targets "
                  "are, so how much the eyes converge on them. Which screen and how wide don't apply.",
                  screen.distance_mm);
    } else if (screen.index >= 0) {
      ui::caption("Shown on screen %d of %d · %.0f × %.0f · %.0f mm wide, %.0f mm from the eyes%s: targets up to ±%.1f° "
                  "horizontally and ±%.1f° vertically across its middle.",
                  screen.index + 1, screen.count, screen.size.x, screen.size.y, screen.width_mm, screen.distance_mm,
                  screen.same_as_window ? " (this window's screen: it covers it while calibrating)" : "", screen.half_h_deg,
                  screen.half_v_deg);
    } else {
      ui::caption("No screen to show the targets on here: a stimulus program can show them itself, from "
                  "calibration.status and the events.");
    }
    ImGui::PopTextWrapPos();
    if (ui::icon_button("rigscreen", Icon::None, "The screen, in Settings · Rig", Tone::Ghost)) open_settings(static_cast<int>(Tab::Rig));
    if (ImGui::IsItemHovered()) ui::tooltip("Which screen, how far from the eyes and how wide: the setup's, kept with the rig.");
  }

  /// Whether the source draws the targets itself (a headset, calibration.list: drawn_by_source): on a
  /// plane at the screen's distance, no screen of this computer's.
  bool source_draws_targets() { return calibration_list().value("drawn_by_source", false); }

  TargetScreen target_screen() {
    TargetScreen t;
    t.distance_mm = std::max(1.0, number(oi::kRigScreenDistance));
    if (source_draws_targets()) return t;  // no screen here: only its distance counts
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    t.count = pio.Monitors.Size;
    if (t.count == 0) return t;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 wc(vp->Pos.x + vp->Size.x * 0.5f, vp->Pos.y + vp->Size.y * 0.5f);
    auto contains = [&](int i) {
      const auto& m = pio.Monitors[i];
      return wc.x >= m.MainPos.x && wc.x < m.MainPos.x + m.MainSize.x && wc.y >= m.MainPos.y && wc.y < m.MainPos.y + m.MainSize.y;
    };
    const int want = static_cast<int>(number(oi::kRigScreenMonitor));
    if (want >= 1 && want <= t.count) {
      t.index = want - 1;
    } else {
      t.index = 0;
      for (int i = 0; i < t.count; ++i) {
        if (!contains(i)) {
          t.index = i;
          break;
        }
        if (i == 0) t.index = 0;
      }
    }
    t.same_as_window = contains(t.index);
    t.pos = pio.Monitors[t.index].MainPos;
    t.size = pio.Monitors[t.index].MainSize;
    // The physical width: the setting, or what the screen reports (GLFW lists screens in the same
    // order as Dear ImGui), or 0.25 mm per point.
    const float scale = pio.Monitors[t.index].DpiScale > 0 ? pio.Monitors[t.index].DpiScale : 1.0f;
    t.pixels = ImVec2(t.size.x * scale, t.size.y * scale);
    t.width_mm = number(oi::kRigScreenWidth);
    t.width_how = "typed";
    if (t.width_mm <= 0) {
      int n = 0;
      GLFWmonitor** mons = glfwGetMonitors(&n);
      int wmm = 0, hmm = 0;
      if (mons && t.index < n) glfwGetMonitorPhysicalSize(mons[t.index], &wmm, &hmm);
      t.width_mm = wmm > 0 ? wmm : t.size.x * 0.25;
      t.width_how = wmm > 0 ? "reported by the display" : "assumed (0.25 mm a point): the display doesn't say";
    }
    // The angles the screen covers at the viewing distance, less the target's radius (25 points).
    t.distance_mm = std::max(1.0, number(oi::kRigScreenDistance));
    const double mm_per_pt = t.width_mm / t.size.x;
    t.half_w_mm = std::max(0.0, (t.size.x * 0.5 - 25) * mm_per_pt);
    t.half_h_mm = std::max(0.0, (t.size.y * 0.5 - 25) * mm_per_pt);
    t.half_h_deg = std::atan(t.half_w_mm / t.distance_mm) * oi::kDegPerRad;
    t.half_v_deg = std::atan(t.half_h_mm / t.distance_mm) * oi::kDegPerRad;
    return t;
  }

  /// What the display chosen is, under its settings (the PI, 2026-11-24): its number, resolution and size,
  /// and where the size comes from; and a button that flashes each display's number (a local display
  /// only: a remote one would be asked through the API, later).
  void draw_display_card() {
    if (source_draws_targets() || settings_filter_[0] != 0) return;  // a plane of its own: the Rig has it; a search
    ImGui::Spacing();
    ui::begin_card("systemdisplay");
    ui::card_title("Display for the targets");
    ui::caption("Which display the calibration's targets are shown on. Part of the rig, so also in Profile, Rig.");
    const auto descs = client_->settings()->descriptors();
    const auto snap = client_->settings()->snapshot();
    const int i = snap->index_of(oi::kRigScreenMonitor);
    if (i >= 0 && i < static_cast<int>(descs.size()) && ImGui::BeginTable("##displayrows", 2, ImGuiTableFlags_SizingStretchProp)) {
      ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.4f);
      ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
      draw_setting_row(descs[static_cast<std::size_t>(i)], snap->value(i), "Display");
      ImGui::EndTable();
    }
    draw_display_info();
    ui::end_card();
  }

  void draw_display_info() {
    const TargetScreen scr = target_screen();
    if (scr.index < 0) {
      ui::caption("No display found.");
      return;
    }
    const double height_mm = scr.width_mm * scr.size.y / std::max(1.0f, scr.size.x);
    char what[240];
    std::snprintf(what, sizeof what, "Display %d of %d: %.0f \xC3\x97 %.0f px, %.0f \xC3\x97 %.0f mm (%s), %.3f mm a pixel.%s",
                  scr.index + 1, scr.count, scr.pixels.x, scr.pixels.y, scr.width_mm, height_mm, scr.width_how,
                  scr.width_mm / std::max(1.0f, scr.pixels.x), scr.same_as_window ? " The window is on it." : "");
    ImGui::PushTextWrapPos(0);
    ui::caption("%s", what);
    ImGui::PopTextWrapPos();
    if (ui::icon_button("identify", Icon::None, "Identify displays", Tone::Ghost)) identify_until_ = ImGui::GetTime() + 2.5;
    if (ImGui::IsItemHovered()) ui::tooltip("Flash each display's number on it, to choose one.");
  }

  /// The numbers flashed on each display by Identify displays: big, on a dark tile, the one the
  /// targets go to marked.
  void draw_identify_displays() {
    if (ImGui::GetTime() >= identify_until_) return;
    const ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    const int chosen = source_draws_targets() ? -1 : target_screen().index;
    for (int i = 0; i < pio.Monitors.Size; ++i) {
      const ImGuiPlatformMonitor& m = pio.Monitors[i];
      const ImVec2 size(220, 220);
      ImGui::SetNextWindowPos(ImVec2(m.MainPos.x + (m.MainSize.x - size.x) * 0.5f, m.MainPos.y + (m.MainSize.y - size.y) * 0.5f));
      ImGui::SetNextWindowSize(size);
      ImGui::PushStyleColor(ImGuiCol_WindowBg, col::vec(col::rgb(0x101010)));
      ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 24);
      ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
      const std::string name = "##identify" + std::to_string(i);
      if (ImGui::Begin(name.c_str(), nullptr,
                       ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                           ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoFocusOnAppearing |
                           ImGuiWindowFlags_NoNav)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 p = ImGui::GetWindowPos();
        const std::string number = std::to_string(i + 1);
        const float big = 150.0f;
        const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(big, FLT_MAX, 0.0f, number.c_str());
        dl->AddText(ImGui::GetFont(), big, ImVec2(p.x + (size.x - ts.x) * 0.5f, p.y + 10), col::kAccent, number.c_str());
        if (i == chosen) {
          const char* t = "targets";
          const ImVec2 tz = ImGui::CalcTextSize(t);
          dl->AddText(ImVec2(p.x + (size.x - tz.x) * 0.5f, p.y + size.y - tz.y - 14), col::kTextDim, t);
        }
      }
      ImGui::End();
      ImGui::PopStyleVar(2);
      ImGui::PopStyleColor();
    }
  }

  /// The targets, full screen, while a procedure runs: a bullseye that shrinks while the eye gets
  /// there, then holds while samples are collected. Esc stops.
  void draw_target_window() {
    const oi::Json st = calibration_status();
    // A headset draws them itself, or the program that started the run (shown_by): this screen stays free to watch the procedure (Calibrate).
    if (!st.value("active", false) || st.value("by_hand", false) || !st.contains("at") || st.value("shown_by", "interface") != "interface") {
      target_shown_ = -1;
      return;
    }
    const TargetScreen screen = target_screen();
    if (screen.index < 0) return;
    const int k = st.value("target", 0);
    if (k != target_shown_) {
      target_shown_ = k;
      target_since_ = oi::now();
    }
    ImGui::SetNextWindowPos(screen.pos);
    ImGui::SetNextWindowSize(screen.size);
    // The luminance behind the targets: the calibration's setting (calibration.background, and its option to vary it during each target), a fraction of the
    // display's range as the run says it now; the target and the words contrast with it.
    const double level = std::clamp(st.value("background", 0.5), 0.0, 1.0);
    const int gray = static_cast<int>(std::floor(level * 255.0));
    const bool bright = level > 0.6;
    const ImU32 disc_color = bright ? IM_COL32(0, 0, 0, 255) : IM_COL32(255, 255, 255, 255);
    const ImU32 dot_color = bright ? IM_COL32(255, 255, 255, 255) : IM_COL32(0, 0, 0, 255);
    const ImU32 words_color = bright ? IM_COL32(30, 30, 30, 255) : IM_COL32(215, 215, 215, 255);
    const ImU32 footer_color = bright ? IM_COL32(90, 90, 90, 255) : IM_COL32(170, 170, 170, 255);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::vec(col::rgb((gray << 16) | (gray << 8) | gray)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    if (ImGui::Begin("Calibration targets", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoDocking)) {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      const double distance = number(oi::kRigScreenDistance);
      const double px_per_mm = screen.size.x / screen.width_mm;
      // Where the line of sight at the target's Fick angles meets the screen (PLUGINS-SPEC 8.3).
      const double h = st["at"][0].get<double>(), v = st["at"][1].get<double>();
      double tx = 1e9, ty = 1e9;  // beyond the screen when the line misses it
      (void)oi::fick_to_screen(h, v, distance, tx, ty);
      const ImVec2 c(screen.pos.x + screen.size.x * 0.5f + static_cast<float>(tx * px_per_mm),
                     screen.pos.y + screen.size.y * 0.5f - static_cast<float>(ty * px_per_mm));
      const float shrink = std::clamp(static_cast<float>(oi::now() - target_since_) / 0.4f, 0.0f, 1.0f);
      const float r = 22.0f - 12.0f * shrink;
      const bool inside = c.x >= screen.pos.x && c.x < screen.pos.x + screen.size.x && c.y >= screen.pos.y &&
                          c.y < screen.pos.y + screen.size.y;
      if (inside) {
        dl->AddCircleFilled(c, r, disc_color, 48);
        dl->AddCircleFilled(c, 3.0f, dot_color, 16);
      } else {
        // Never a silently empty screen: say where the target would be, and how to fix it.
        const ImVec2 mid(screen.pos.x + screen.size.x * 0.5f, screen.pos.y + screen.size.y * 0.5f);
        char msg[160];
        std::snprintf(msg, sizeof msg, "Target %d at (%.0f°, %.0f°) is off this screen. Esc stops; then fit the targets in Calibrate.",
                      k + 1, h, v);
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ImVec2(mid.x - ts.x * 0.5f, mid.y - ts.y * 0.5f), words_color, msg);
      }
      char buf[128];
      const std::string pass = st.value("passes", 1) > 1 ? " · pass " + std::to_string(st.value("pass", 0) + 1) + " of " + std::to_string(st.value("passes", 1)) : std::string();
      std::snprintf(buf, sizeof buf, "%s%s · target %d of %d · Esc stops", st.value("name", "").c_str(), pass.c_str(), k + 1, st.value("targets", 0));
      dl->AddText(ImVec2(screen.pos.x + 16, screen.pos.y + screen.size.y - 28), footer_color, buf);
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) run("calibration.stop");
  }

  /// The gaze on the calibration screen (Calibrate · "Show the gaze on this screen"): a window of
  /// its own over the whole screen, transparent, always on top and letting clicks through, with a
  /// dot where each eye's line of sight meets the screen: the calibration's screen point, or its
  /// angles projected at the screen's distance, as the targets are.
  void draw_gaze_overlay() {
    if (calibration_status().value("active", false)) return;  // the subject shouldn't see it on the targets
    const oi::SampleRef sample = client_->display().sample;
    if (!sample) return;
    const TargetScreen screen = target_screen();
    if (screen.index < 0) return;
    const double px_per_mm = screen.size.x / screen.width_mm;
    auto at_mm = [&](double x, double y) {
      return ImVec2(screen.pos.x + screen.size.x * 0.5f + static_cast<float>(x * px_per_mm),
                    screen.pos.y + screen.size.y * 0.5f - static_cast<float>(y * px_per_mm));
    };
    struct Dot {
      ImVec2 at;
      ImU32 color;
    };
    std::vector<Dot> dots;
    const oi::EyePlaces places = eyes_now(calibration_list());
    for (oi::Eye eye : oi::kEyes) {
      double x = 0, y = 0;
      if (const auto p = sample->read<oi::out::GazeScreenPoint>(eye); p.good()) {
        dots.push_back({at_mm(p->point.x, p->point.y), eye_color(eye)});
      } else if (const auto a = sample->read<oi::out::EyeAngles>(eye);
                 a.good() && oi::eye_to_screen(a->h, a->v, places[static_cast<std::size_t>(oi::index(eye))],
                                               screen.distance_mm, x, y)) {
        dots.push_back({at_mm(x, y), eye_color(eye)});  // the eye's line of sight, from its place, on the screen
      }
    }
    // One dot per eye (as asked); both eyes together only when no eye has its own (a webcam network).
    if (const auto b = sample->read<oi::out::GazeConjugateScreenPoint>(); dots.empty() && b.good()) {
      dots.push_back({at_mm(b->point.x, b->point.y), col::kBoth});
    }
    if (dots.empty()) return;
    // Its own platform window: never merged into the app's, no inputs (clicks go through), on top,
    // and cleared to nothing rather than black (main(): the renderer's hook).
    ImGuiWindowClass wc;
    wc.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoInputs | ImGuiViewportFlags_TopMost | ImGuiViewportFlags_NoAutoMerge |
                                  ImGuiViewportFlags_NoTaskBarIcon | ImGuiViewportFlags_NoFocusOnAppearing |
                                  ImGuiViewportFlags_NoDecoration | ImGuiViewportFlags_NoRendererClear;
    ImGui::SetNextWindowClass(&wc);
    ImGui::SetNextWindowPos(screen.pos);
    ImGui::SetNextWindowSize(screen.size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    if (ImGui::Begin("##gaze_overlay", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav |
                         ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoDocking)) {
      ImDrawList* dl = ImGui::GetWindowDrawList();
      // The Calibrate tab's colors: left blue, right orange, both white; a dark ring for any background.
      for (const auto& d : dots) {
        dl->AddCircleFilled(d.at, 9.0f, d.color, 32);
        dl->AddCircle(d.at, 10.0f, IM_COL32(0, 0, 0, 220), 32, 2.0f);
      }
    }
    ImGui::End();
    ImGui::PopStyleVar(3);
  }

  // ---- Tracking: Cameras, Eyes, Calibrate, Monitor (UI-SPEC 3) ----

  // ---- The shared layout of a tab (UI-SPEC 3.1) ----

  /// What a tab supplies to the shared layout: its actions (buttons on the tabs' row, to the right of them, one line), its
  /// main area and its optional Advanced drawer on the right. A tab with no `advanced` has no drawer and no toggle.
  struct ViewParts {
    std::function<void()> actions, main, advanced;
    std::string help;          ///< what the screen is for and what to do there, in the Help button's popup
    bool scroll_main = false;  ///< the main area scrolls when it does not fit (otherwise it is drawn to fit)
  };

  /// The tab's key in the preferences' `advanced_open`.
  static const char* view_key(View v) {
    switch (v) {
      case View::Eyes: return "eyes";
      case View::Cameras: return "cameras";
      case View::Monitor: return "monitor";
      case View::Calibrate: return "calibrate";
      case View::Debug: return "debug";
    }
    return "";
  }

  /// Whether a tab's Advanced drawer is open: each tab keeps its own, in the app's preferences (never in the profile).
  bool drawer_open(View v) {
    if (!drawers_loaded_) {
      drawers_loaded_ = true;
      const oi::Json open = read_preferences().value("advanced_open", oi::Json::object());
      if (open.is_object()) {
        for (const auto& [key, value] : open.items()) {
          if (value.is_boolean()) drawer_open_[key] = value.get<bool>();
        }
      }
    }
    const auto it = drawer_open_.find(view_key(v));
    return it != drawer_open_.end() && it->second;
  }

  void set_drawer_open(View v, bool open) {
    drawer_open(v);  // read first
    drawer_open_[view_key(v)] = open;
    if (smoke_screenshot_drawers_) return;  // a smoke run changes nothing the user keeps
    oi::Json prefs = read_preferences();
    if (!prefs.contains("advanced_open") || !prefs["advanced_open"].is_object()) prefs["advanced_open"] = oi::Json::object();
    prefs["advanced_open"][view_key(v)] = open;
    write_preferences(prefs);
  }

  /// The tab's actions on the tabs' row, after a divider, and the one Advanced toggle at the row's right end.
  void draw_view_bar(View v, const ViewParts& parts, float row_y, float row_h) {
    const float line_h = ImGui::GetFrameHeight();
    if (parts.actions) {
      ImGui::SameLine(0, 14);
      const ImVec2 at = ImGui::GetCursorScreenPos();
      ImGui::GetWindowDrawList()->AddLine(ImVec2(at.x, at.y + 4), ImVec2(at.x, at.y + row_h - 4), col::kBorder, 1.5f);
      ImGui::SameLine(0, 14);
      ImGui::SetCursorPosY(row_y + (row_h - line_h) * 0.5f);
      parts.actions();
    }
    // At the row's right end: Advanced, then Help.
    const float w = parts.advanced ? 118.0f : 0.0f, help_w = parts.help.empty() ? 0.0f : line_h;
    if (!parts.help.empty()) {
      ImGui::SameLine();
      ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - help_w);
      ImGui::SetCursorPosY(row_y + (row_h - line_h) * 0.5f);
      if (ui::icon_button("help", Icon::None, "?", Tone::Neutral, true, 0, help_w)) ImGui::OpenPopup("##viewhelp");
      if (ImGui::IsItemHovered()) ui::tooltip("What this screen is for and what to do on it.");
      ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y + 6), ImGuiCond_Appearing, ImVec2(1, 0));
      if (ImGui::BeginPopup("##viewhelp")) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30);
        ImGui::TextUnformatted(parts.help.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndPopup();
      }
    }
    if (!parts.advanced) return;
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetWindowContentRegionMax().x - help_w - (help_w > 0 ? 8.0f : 0.0f) - w);
    ImGui::SetCursorPosY(row_y + (row_h - line_h) * 0.5f);
    const bool open = drawer_open(v);
    if (ui::icon_button("advanced_toggle", Icon::Panel, "Advanced", open ? Tone::Primary : Tone::Neutral, true, 0, w)) set_drawer_open(v, !open);
    if (ImGui::IsItemHovered()) ui::tooltip(open ? "Hide the advanced panel." : "Show the advanced panel: every setting of this tab.");
  }

  /// The tab's main area and, when open, its Advanced drawer at the right, scrolling by itself.
  void draw_view_body(View v, const ViewParts& parts) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const bool drawer = parts.advanced && drawer_open(v);
    const float gap = 12;
    const float drawer_w = drawer ? std::clamp(avail.x * 0.34f, 380.0f, 540.0f) : 0.0f;
    ImGui::BeginChild("##main", ImVec2(drawer ? avail.x - drawer_w - gap : 0, 0), ImGuiChildFlags_None,
                      parts.scroll_main ? 0 : ImGuiWindowFlags_NoScrollbar);
    if (parts.main) parts.main();
    ImGui::EndChild();
    if (!drawer) return;
    ImGui::SameLine(0, gap);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
    ImGui::BeginChild("##advanced", ImVec2(drawer_w, 0), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    parts.advanced();
    ImGui::EndChild();
  }

  /// The tab's three parts, when it is on the shared layout; none for the others.
  ViewParts view_parts(View v, const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    ViewParts parts;
    if (v == View::Eyes) {
      parts.actions = [this] {
        draw_eyes_top();
        if (stats_.recording) {
          ImGui::SameLine(0, 16);
          ui::pill("Recording: changes are logged", col::kRecord, true);
        }
      };
      parts.main = [this, &frames, &sample] { draw_eyes_view(frames, sample); };
      parts.advanced = [this] { draw_adjust_all(); };
      parts.scroll_main = true;
      parts.help = "Eyes: check that each eye is tracked well before you calibrate or record.\n\n"
                   "Each image is what the tracker found on that eye: the pupil's outline and center, the glints, the iris. Under it are the "
                   "settings that change from subject to subject. Move the pupil threshold until the outline follows the pupil (Auto threshold "
                   "sets both eyes' thresholds once, from the picture now), and the glint threshold until only the lights' reflections are marked. "
                   "Overlays chooses what is drawn on the images.\n\n"
                   "Advanced opens every other setting of the tracking steps, to try while you watch the eyes. Changes apply at once; they are "
                   "saved with the profile when you Save it.";
    } else if (v == View::Cameras) {
      if (any_roi_smaller(frames, cameras())) {
        parts.actions = [this] {
          draw_cameras_action();
          if (stats_.recording) {
            ImGui::SameLine(0, 16);
            ui::pill("Recording: changes are logged", col::kRecord, true);
          }
        };
      }
      parts.main = [this, &frames, &sample] { draw_cameras_view(frames, sample); };
      parts.help = "Cameras: set up what each camera sees before anything else.\n\n"
                   "Each card is a camera's whole sensor with the frame it sends and the region where each eye is looked for (drag its corners to "
                   "change it). Under it: which eye the camera sees and how, its region's position, and its gain and exposure. Center eyes moves "
                   "every camera's region onto its eye once.";
    } else if (v == View::Calibrate) {
      parts.actions = [this] { draw_calibrate_actions(); };
      parts.main = [this, &frames, &sample] { draw_calibrate_main(frames, sample); };
      parts.advanced = [this] { draw_calibrate_advanced(); };
      parts.help = "Calibrate: turn the eyes' positions in the images into gaze, in degrees.\n\n"
                   "Start calibration: the subject looks at each target on the target screen in turn (the screen is set in Settings, Rig); "
                   "the eyes' images on the left show that the pupil is still found, and under them where it was in the image. When it ends, "
                   "each eye is graded good (its largest error under 1°), fair (under 2°) or bad, and the display shows where each eye looked "
                   "at each target.\n\n"
                   "Calibrate, 1 target / Drift correction: the subject looks at the center target; it places a typical eye the first time and "
                   "corrects for the head having moved after that.\n\n"
                   "Other ways (the arrow): placing the eye by hand, from the eyes' own movements, or on a reference tracker.\n\n"
                   "Advanced: every setting of the procedures, the last result, the models in effect, and saving, loading or clearing the calibration.";
    }
    return parts;
  }

  void draw_tracking() {
    // In the order a session goes (the PI, 2026-11-15): the cameras, the tracking on each eye, the
    // calibration, then watching.
    // Debug last, only in debug mode (UI-SPEC 14).
    const char* tabs[] = {"Cameras", "Eyes", "Calibrate", "Monitor", "Debug"};
    static constexpr View kTabViews[] = {View::Cameras, View::Eyes, View::Calibrate, View::Monitor, View::Debug};
    const int count = debug_mode() ? 5 : 4;
    if (count == 4 && view_ == View::Debug) view_ = View::Monitor;
    int tab = 0;
    for (int i = 0; i < count; ++i) {
      if (kTabViews[i] == view_) tab = i;
    }
    // The newest sample and the frames it was measured on: overlays sit on their own frame.
    const oi::Display display = client_->display();
    const std::vector<oi::FrameRef>& frames = display.frames;
    const bool have_frames = !frames.empty() && running();
    const ViewParts parts = have_frames ? view_parts(view_, frames, display.sample) : ViewParts{};
    const float row_y = ImGui::GetCursorPosY();
    constexpr float kRowH = 34;
    ImGui::PushFont(ui::fonts().body);
    if (ui::segmented("tabs", tabs, count, &tab, static_cast<int>(kRowH))) view_ = kTabViews[tab];
    ImGui::PopFont();
    if (view_ == View::Debug) {
      ImGui::SameLine(0, 24);
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 8);
      ui::caption("Each image is made only while it's open, on this computer only.");
    } else if (view_ == View::Monitor) {
      draw_monitor_header();
    } else if (parts.actions || parts.advanced || !parts.help.empty()) {
      draw_view_bar(view_, parts, row_y, kRowH);
    } else if (stats_.recording) {
      ImGui::SameLine(0, 24);
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3);
      ui::pill("Recording: changes are logged", col::kRecord, true);
    }
    ImGui::SetCursorPosY(row_y + kRowH);
    ImGui::Spacing();

    const bool playback = stats_.seekable && running();
    const float playback_h = playback ? ImGui::GetFrameHeight() + 26 : 0;
    const float body_h = ImGui::GetContentRegionAvail().y - (playback ? playback_h + ImGui::GetStyle().ItemSpacing.y : 0);
    ImGui::BeginChild("##view", ImVec2(0, body_h), ImGuiChildFlags_None, view_ == View::Debug ? 0 : ImGuiWindowFlags_NoScrollbar);
    if (!have_frames) {
      // Waiting for the first frames (a camera opening): a spinner and what's happening.
      const std::string text = busy_ ? busy_text() : starting_text();
      empty_state(text.c_str(), true);
    } else if (parts.main) {
      draw_view_body(view_, parts);
    } else if (view_ == View::Cameras) {
      draw_cameras_view(frames, display.sample);
    } else if (view_ == View::Debug) {
      draw_debug(display.sample);
    } else {
      draw_monitor(frames, display.sample);
    }
    ImGui::EndChild();
    if (playback) {
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
      ImGui::BeginChild("playback", ImVec2(0, playback_h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoScrollbar);
      draw_playback();
      ImGui::EndChild();
      ImGui::PopStyleColor();
    }
  }

  static void empty_state(const char* title, bool waiting = false) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    if (waiting) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      ui::spinner(ImGui::GetWindowDrawList(), ImVec2(p.x + avail.x * 0.5f, p.y + avail.y * 0.45f - 40), 18, col::kAccent);
    }
    ImGui::PushFont(ui::fonts().large);
    const ImVec2 ts = ImGui::CalcTextSize(title);
    ImGui::SetCursorPos(ImVec2((avail.x - ts.x) * 0.5f, avail.y * 0.45f));
    ImGui::TextColored(col::vec(col::kTextDim), "%s", title);
    ImGui::PopFont();
  }

  // ---- The Debug tab (UI-SPEC 14) ----

  /// Debug mode, the system setting (PLUGINS-SPEC 10): the Debug tab is there only while it's on.
  bool debug_mode() {
    const oi::Value v = value_of(oi::kDebugMode);
    return std::holds_alternative<bool>(v) && std::get<bool>(v);
  }

  /// A debug image as drawn: its texture, made again when a newer image comes.
  struct DebugTexture : Texture {
    std::uint64_t serial = 0;  // the image it was made from (DebugImage::serial)
  };
  std::map<std::string, DebugTexture> debug_textures_;
  /// Where the mouse is across a step's images, for each eye and step (0–1 of the width; negative:
  /// not over them): a line at the same angle on each, to compare them column by column.
  std::map<std::string, float> debug_hover_;
  /// The newest frame an image was made on, for each eye's column (shown once, at its top).
  std::array<std::uint64_t, 2> debug_frame_{};

  /// The steps' debug images (PLUGINS-SPEC 10), each eye in a column as in the Eyes tab: every eye
  /// step in use that declares some, its images closed at first. An open one is asked for every
  /// frame, which is what makes the step make it; a closed one costs nothing.
  void draw_debug(const oi::SampleRef& sample) {
    if (!local()) {
      empty_state("Debug images are shown only on the computer that tracks");
      return;
    }
    struct Step {
      std::string id, name;
      const oi::Json* images;
    };
    std::vector<Step> steps;
    for (const auto& st : steps_in_use()) {
      if (st.list != "eye") continue;  // eye steps only, for now
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("debug_images")) continue;
      steps.push_back({st.id, e->value("name", st.component), &(*e)["debug_images"]});
    }
    if (steps.empty()) {
      empty_state("No step in use draws debug images");
      return;
    }
    const bool facing = std::get<std::string>(value_of("ui.eye_order")) != "by name";
    std::vector<oi::Eye> shown;
    for (oi::Eye eye : {facing ? oi::Eye::Right : oi::Eye::Left, facing ? oi::Eye::Left : oi::Eye::Right}) {
      if (sample && sample->layout().view_of(eye) >= 0) shown.push_back(eye);
    }
    if (shown.empty()) {
      empty_state("No eye is tracked");
      return;
    }
    const float gap = 16;
    const auto columns = static_cast<float>(shown.size());
    const float col_w = (ImGui::GetContentRegionAvail().x - gap * (columns - 1)) / columns;
    for (std::size_t k = 0; k < shown.size(); ++k) {
      const oi::Eye eye = shown[k];
      const int view = sample->layout().view_of(eye);  // its first view
      if (k > 0) ImGui::SameLine(0, gap);
      ImGui::PushID(oi::index(eye));
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
      ImGui::BeginChild("##debug", ImVec2(col_w, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
      ImGui::PopStyleColor();
      ImGui::TextColored(col::vec(eye_color(eye)), "%s", eye_name(eye));
      std::uint64_t& newest = debug_frame_[static_cast<std::size_t>(oi::index(eye))];
      if (newest > 0) {
        ImGui::SameLine(0, 12);
        ui::caption("frame %llu", static_cast<unsigned long long>(newest));
      }
      for (const Step& st : steps) {
        ui::group_header(st.name.c_str());
        const std::string step_key = std::to_string(view) + "/" + st.id;
        const float hover = debug_hover_.contains(step_key) ? debug_hover_[step_key] : -1.0f;
        float hover_next = -1.0f;
        for (const auto& def : *st.images) {
          const std::string id = def.value("id", "");
          const std::string key = step_key + "/" + id;
          if (debug_open_all_) ImGui::SetNextItemOpen(true, ImGuiCond_Once);
          const bool open = ImGui::CollapsingHeader((def.value("title", id) + "###" + key).c_str());
          if (ImGui::IsItemHovered() && !def.value("help", "").empty()) ui::tooltip("%s", def.value("help", "").c_str());
          if (!open) {
            if (const auto it = debug_textures_.find(key); it != debug_textures_.end()) {
              it->second.release();
              debug_textures_.erase(it);
            }
            continue;
          }
          const auto image = client_->debug_image(view, st.id, id);
          if (!image || image->width <= 0 || image->height <= 0) {
            ui::caption("Not made yet: the step makes it on the frames it measures.");
            continue;
          }
          newest = std::max(newest, image->frame_number);
          const float x = draw_debug_image(key, *image, def.value("black", 0.0f), def.value("white", 1.0f),
                                           def.value("stretch", false), hover);
          if (x >= 0) hover_next = x;
        }
        debug_hover_[step_key] = hover_next;
      }
      ImGui::EndChild();
      ImGui::PopID();
    }
  }

  /// One debug image across the column's width, each row `row_height` columns tall: values from
  /// `black` to `white` in gray (`stretch`: from its own darkest to its brightest, the 1 % beyond
  /// each clipped), NaN (not seen) in a color. A line where the mouse is on this step's images
  /// (`hover`, 0–1 across); returns where it is on this one, or -1.
  float draw_debug_image(const std::string& key, const oi::DebugImage& image, float black, float white, bool stretch,
                         float hover) {
    DebugTexture& t = debug_textures_[key];
    if (!t.id || t.serial != image.serial) {
      t.serial = image.serial;
      if (stretch) {
        std::vector<float> seen;
        for (const float x : image.pixels) {
          if (std::isfinite(x)) seen.push_back(x);
        }
        if (!seen.empty()) {
          const auto at = [&](double q) {
            auto it = seen.begin() + static_cast<std::ptrdiff_t>(q * static_cast<double>(seen.size() - 1));
            std::nth_element(seen.begin(), it, seen.end());
            return *it;
          };
          black = at(0.01);
          white = at(0.99);
        }
      }
      t.rgba.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);
      const float span = white != black ? white - black : 1.0f;
      for (std::size_t i = 0; i < image.pixels.size(); ++i) {
        const float x = image.pixels[i];
        std::uint8_t* p = &t.rgba[i * 4];
        if (std::isfinite(x)) {
          const auto g = static_cast<std::uint8_t>(std::lround(255.0f * std::clamp((x - black) / span, 0.0f, 1.0f)));
          p[0] = p[1] = p[2] = g;
        } else {
          p[0] = 0x6A, p[1] = 0x2A, p[2] = 0x3A;  // not seen: a dull red, apart from every gray
        }
        p[3] = 255;
      }
      t.upload(image.width, image.height);
    }
    const float w = ImGui::GetContentRegionAvail().x;
    const float h = std::max(8.0f, w * static_cast<float>(image.height) * image.row_height / static_cast<float>(image.width));
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::Image(t.im(), ImVec2(w, h));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float at = -1.0f;
    if (ImGui::IsItemHovered()) {
      at = std::clamp((ImGui::GetIO().MousePos.x - p0.x) / w, 0.0f, 0.999f);
      const int cx = static_cast<int>(at * static_cast<float>(image.width));
      const int cy = std::clamp(static_cast<int>((ImGui::GetIO().MousePos.y - p0.y) / h * static_cast<float>(image.height)), 0, image.height - 1);
      const float v = image.pixels[static_cast<std::size_t>(cy) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(cx)];
      if (std::isfinite(v)) ui::tooltip("Column %d, row %d: %.2f", cx, cy, static_cast<double>(v));
      else ui::tooltip("Column %d, row %d: not seen", cx, cy);
    }
    if (hover >= 0) {
      const float lx = p0.x + hover * w;
      dl->AddLine(ImVec2(lx, p0.y), ImVec2(lx, p0.y + h), col::alpha(col::kAccent, 200), 1.0f);
    }
    ImGui::Spacing();
    return at;
  }

  // ---- The Eyes tab (UI-SPEC 5.1) ----

  /// One view's image in the Eyes view: its region of the camera image, what was measured on it, and
  /// the preview of the setting in use.
  void draw_eye_view_image(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample, oi::Eye eye, int view,
                           int rank, const oi::EyeRegion& m, ImVec2 box0, ImVec2 box, const std::string& label) {
    const int e = oi::index(eye);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const oi::Frame* f = m.camera >= 0 && m.camera < static_cast<int>(frames.size()) && frames[static_cast<std::size_t>(m.camera)]
                             ? frames[static_cast<std::size_t>(m.camera)].get()
                             : nullptr;
    const EyeOutputs er = sample ? view_outputs(*sample, eye, view) : EyeOutputs{};
    const EyeOutputs* resampled = nullptr;
    if (er.tracked && er.resampled() && er.camera >= 0 && er.camera < static_cast<int>(frames.size()) &&
        frames[static_cast<std::size_t>(er.camera)]) {
      resampled = &er;
    }
    if (resampled) {
      // A webcam: the level, fixed-scale eye image that follows the head (UI-SPEC 5.1).
      if (textures_.size() < frames.size()) textures_.resize(frames.size());
      const oi::Frame& cf = *frames[static_cast<std::size_t>(resampled->camera)];
      textures_[static_cast<std::size_t>(resampled->camera)].update(cf);
      draw_resampled_eye(dl, textures_[static_cast<std::size_t>(resampled->camera)], cf, *resampled, box0, box, *sample, view);
      const float side = std::min(box.x, box.y);
      const ImVec2 q0(box0.x + (box.x - side) * 0.5f, box0.y + (box.y - side) * 0.5f);
      chip(ImVec2(q0.x + 10, q0.y + 10), label.c_str(), eye_color(eye));
    } else if (f) {
      if (textures_.size() < frames.size()) textures_.resize(frames.size());
      textures_[static_cast<std::size_t>(m.camera)].update(*f);
      const oi::Rect r = visible_region(*f, m.region);
      const oi::Rect& roi = f->info().roi;
      const float scale = std::min(box.x / static_cast<float>(r.width), box.y / static_cast<float>(r.height));
      const ImVec2 sz(static_cast<float>(r.width) * scale, static_cast<float>(r.height) * scale);
      const ImVec2 p0(box0.x + (box.x - sz.x) * 0.5f, box0.y + (box.y - sz.y) * 0.5f);
      const ImVec2 p1(p0.x + sz.x, p0.y + sz.y);
      const ImVec2 uv0(static_cast<float>(r.x - roi.x) / static_cast<float>(f->width()),
                       static_cast<float>(r.y - roi.y) / static_cast<float>(f->height()));
      const ImVec2 uv1(static_cast<float>(r.x - roi.x + r.width) / static_cast<float>(f->width()),
                       static_cast<float>(r.y - roi.y + r.height) / static_cast<float>(f->height()));
      dl->AddImageRounded(textures_[static_cast<std::size_t>(m.camera)].im(), p0, p1, uv0, uv1, IM_COL32_WHITE, 8);
      // Preview of the parameter in use (from the previous frame's controls): only while adjusted.
      if (preview_.eye == e && (preview_.view < 0 || preview_.view == view)) {
        tint_slot_ = 0;
        draw_preview(dl, *f, r, p0, scale, eye, view, rank, sample, preview_.path);
      }
      int pinned_slot = 0;
      // The ones pinned in the profile stay drawn (the one being adjusted is already).
      for (const auto& base : overlay_list("pinned")) {
        if (!in_use(base)) continue;
        const auto settings = client_->settings();
        const std::string own = base + oi::Settings::view_suffix(oi::index(eye), rank);
        const std::string path = settings->index_of(own) >= 0 ? own : base + eye_suffix(eye);
        if (settings->index_of(path) < 0 || (preview_.eye == e && preview_.path == path)) continue;
        tint_slot_ = std::min<int>(++pinned_slot, static_cast<int>(kTintsPerView) - 1);
        draw_preview(dl, *f, r, p0, scale, eye, view, rank, sample, path);
      }
      tint_slot_ = 0;
      if (er.tracked && sample) {
        // On the image only (the PI: "in the eyes view let's not draw outside the frame of the image").
        ImageMap map = crop_map(p0, scale, r);
        dl->PushClipRect(p0, p1, true);
        draw_step_overlays(dl, map, *sample, view);
        dl->PopClipRect();
      }
      draw_scale_bar(dl, p0, p1, scale, oi::index(eye), m.camera, crop_map(p0, scale, r).to_screen);
      chip(ImVec2(p0.x + 10, p0.y + 10), label.c_str(), eye_color(eye));
    } else {
      const char* t = "No image yet";
      const ImVec2 ts = ImGui::CalcTextSize(t);
      dl->AddText(ImVec2(box0.x + (box.x - ts.x) * 0.5f, box0.y + box.y * 0.5f), col::kTextFaint, t);
    }
  }

  /// An image of both eyes together (PLUGINS-SPEC 19.4): where its step cut it in this frame (a
  /// webcam network's strip), from the sample.
  void draw_both_view_image(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample, int view,
                            const oi::EyeRegion& m, ImVec2 box0, ImVec2 box) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const oi::Frame* f = m.camera >= 0 && m.camera < static_cast<int>(frames.size()) && frames[static_cast<std::size_t>(m.camera)]
                             ? frames[static_cast<std::size_t>(m.camera)].get()
                             : nullptr;
    const oi::ViewInfo* info = sample && view < oi::kMaxViews ? &sample->info.views[static_cast<std::size_t>(view)] : nullptr;
    oi::Rect r = info && info->tracked ? info->region : oi::Rect{};
    if (f && !r.empty()) {
      const oi::Rect& roi = f->info().roi;
      const int x0 = std::max(r.x, roi.x), y0 = std::max(r.y, roi.y);
      const int x1 = std::min(r.x + r.width, roi.x + roi.width), y1 = std::min(r.y + r.height, roi.y + roi.height);
      r = x1 > x0 && y1 > y0 ? oi::Rect{x0, y0, x1 - x0, y1 - y0} : oi::Rect{};
    }
    if (!f || r.empty()) {
      const char* t = !f ? "No image yet" : "Looking for the face";
      const ImVec2 ts = ImGui::CalcTextSize(t);
      dl->AddText(ImVec2(box0.x + (box.x - ts.x) * 0.5f, box0.y + box.y * 0.5f), col::kTextFaint, t);
      chip(ImVec2(box0.x + 10, box0.y + 10), "Both eyes", col::kBoth);
      return;
    }
    if (textures_.size() < frames.size()) textures_.resize(frames.size());
    textures_[static_cast<std::size_t>(m.camera)].update(*f);
    const oi::Rect& roi = f->info().roi;
    // At most 4 times its pixels: a small strip stays readable rather than blocks.
    const float scale = std::min({box.x / static_cast<float>(r.width), box.y / static_cast<float>(r.height), 4.0f});
    const ImVec2 sz(static_cast<float>(r.width) * scale, static_cast<float>(r.height) * scale);
    const ImVec2 p0(box0.x + (box.x - sz.x) * 0.5f, box0.y + (box.y - sz.y) * 0.5f);
    const ImVec2 uv0(static_cast<float>(r.x - roi.x) / static_cast<float>(f->width()),
                     static_cast<float>(r.y - roi.y) / static_cast<float>(f->height()));
    const ImVec2 uv1(static_cast<float>(r.x - roi.x + r.width) / static_cast<float>(f->width()),
                     static_cast<float>(r.y - roi.y + r.height) / static_cast<float>(f->height()));
    dl->AddImageRounded(textures_[static_cast<std::size_t>(m.camera)].im(), p0, ImVec2(p0.x + sz.x, p0.y + sz.y), uv0, uv1,
                        IM_COL32_WHITE, 8);
    chip(ImVec2(p0.x + 10, p0.y + 10), "Both eyes", col::kBoth);
  }

  /// The scale and the nose, together, at the bottom of an image shown from `p0` to `p1` with `scale`
  /// screen px to an image px, `to_screen` taking sensor pixels to the screen. The scale: a bar 5 mm
  /// long at the pupil's distance, as the rig gives the pixel's size (oi::eye_view_in), for eye `eye`
  /// (-1: the first eye camera `camera` shows); left out when the rig doesn't say or the bar wouldn't
  /// fit. The nose (the PI, 2026-11-25: so mirrored or not is never in doubt): the point between the
  /// eyes projected through the camera as the rig has it (pose, lens) says which side of the
  /// image it is on; the bar sits in that bottom corner, with a faint N at the edge. Without the rig's
  /// word, the left, and no N. Each is one of the Overlays' choices ("scale", "nose"), hidden or not
  /// in the profile.
  void draw_scale_bar(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float scale, int eye, int camera,
                      const std::function<ImVec2(double, double)>& to_screen) {
    const bool want_scale = !overlay_hidden("scale"), want_nose = !overlay_hidden("nose");
    if (!(want_scale || want_nose)) return;
    const auto& rig = client_->settings()->snapshot()->rig_ptr();
    if (!rig || camera < 0) return;
    const oi::CameraRig& cr = rig->camera(camera);
    // Which side the nose is on: left or right of the image's middle.
    bool nose_known = false, right = false, vertical = false, top = false;
    const oi::Vec3 nose3 = oi::inverse(oi::rig_from_camera(cr))(oi::Vec3{.x = 0.0, .y = 0.0, .z = 0.0});
    if (nose3.z > 1.0 && cr.focal_px > 0 && cr.sensor_width > 0 && cr.sensor_height > 0) {
      const double u = cr.focal_px * nose3.x / nose3.z;  // the image as the views show it: a mirror's flip is undone in the frames
      const double v = cr.focal_px * nose3.y / nose3.z;
      const ImVec2 at = to_screen(0.5 * cr.sensor_width + cr.principal_x + u, 0.5 * cr.sensor_height + cr.principal_y + v);
      nose_known = true;
      // The side of the image it is nearest: left or right, or (a camera on its side, rotated) above or below.
      const float dx = at.x - (p0.x + p1.x) * 0.5f, dy = at.y - (p0.y + p1.y) * 0.5f;
      vertical = std::abs(dy) * (p1.x - p0.x) > std::abs(dx) * (p1.y - p0.y);  // in units of the image's own size
      right = dx > 0;
      top = dy < 0;
    }
    if (eye < 0) {
      for (const auto& v : views_list()) {
        if (v.camera == camera && !v.both) {
          eye = oi::index(v.eye);
          break;
        }
      }
    }
    const ImU32 c = IM_COL32(255, 255, 255, 200), shade = IM_COL32(0, 0, 0, 190), faint = IM_COL32(255, 255, 255, 120);
    const float edge = 12.0f, y = p1.y - 14.0f;
    float inner = edge;  // where the bar starts, from the corner it's in
    if (want_nose && nose_known) {
      ImGui::PushFont(ui::fonts().small);
      const ImVec2 ns = ImGui::CalcTextSize("N");
      const float nx = vertical ? (p0.x + p1.x - ns.x) * 0.5f : right ? p1.x - edge - ns.x : p0.x + edge;
      const float ny = vertical && top ? p0.y + edge : y - ns.y * 0.5f;
      dl->AddText(ImVec2(nx + 1, ny + 1), shade, "N");
      dl->AddText(ImVec2(nx, ny), faint, "N");
      ImGui::PopFont();
      if (!vertical) inner = edge + ns.x + 6.0f;
      else right = false;  // the bar keeps the bottom left corner
    }
    if (!want_scale || eye < 0) return;
    const double mm_per_px = oi::eye_view_in(*rig, eye, camera).mm_per_px;
    constexpr double kMm = 5.0;
    const float len = static_cast<float>(kMm / mm_per_px) * scale;
    if (!(mm_per_px > 0) || !std::isfinite(len) || len < 14.0f || len > (p1.x - p0.x) * 0.45f) return;
    const float x = right ? p1.x - inner - len : p0.x + inner;
    dl->AddLine(ImVec2(x, y), ImVec2(x + len, y), shade, 4.0f);
    dl->AddLine(ImVec2(x, y), ImVec2(x + len, y), c, 2.0f);
    for (float ex : {x, x + len}) dl->AddLine(ImVec2(ex, y - 3), ImVec2(ex, y + 3), c, 1.5f);
    const ImVec2 ts = ImGui::CalcTextSize("5 mm");
    dl->AddText(ImVec2(x + (len - ts.x) * 0.5f + 1, y - 5 - ts.y + 1), shade, "5 mm");
    dl->AddText(ImVec2(x + (len - ts.x) * 0.5f, y - 5 - ts.y), c, "5 mm");
  }

  /// What the eye images keep drawn, saved with the profile (UI-SPEC 8.2): a check for each step's
  /// overlay (the pupil's outline, the glints, the 3D eye model...), and one for each subject
  /// parameter's preview, which is drawn only while adjusted unless it's checked here.
  void draw_overlay_choices() {
    std::vector<std::pair<std::string, std::string>> overlays, previews;  // (id, label)
    overlays.emplace_back("scale", "Scale (5 mm)");
    overlays.emplace_back("nose", "Nose side (N)");
    for (const auto& st : steps_in_use()) {
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("overlay") || (*e)["overlay"].empty()) continue;
      // A check for the step's own marks, and one for each layer its other marks name (the pupil's fitted shape).
      const std::string name = e->value("name", st.component);
      bool own = false;
      std::vector<std::string> layers;
      for (const auto& m : (*e)["overlay"]) {
        const std::string layer = m.value("layer", "");
        if (layer.empty()) own = true;
        else if (std::find(layers.begin(), layers.end(), layer) == layers.end()) layers.push_back(layer);
      }
      if (own) overlays.emplace_back(st.id, name);
      for (const auto& layer : layers) overlays.emplace_back(st.id + "/" + layer, name + ": " + layer);
    }
    const auto settings = client_->settings();
    const auto snap = settings->snapshot();
    for (const auto& base : adjust_parameters()) {
      if (!in_use(base)) continue;
      const int idx = settings->index_of(base + ".left") >= 0 ? settings->index_of(base + ".left") : settings->index_of(base + ".right");
      if (idx < 0 || idx >= snap->size() || snap->desc(idx).preview.empty()) continue;
      previews.emplace_back(base, subject_label(base));
    }
    if (overlays.empty() && previews.empty()) return;
    // One small button; the checks are in its popup, so the view stays uncrowded.
    const auto hidden = overlay_list("hidden");
    const auto pinned = overlay_list("pinned");
    const int on_count = static_cast<int>(overlays.size()) - static_cast<int>(std::count_if(overlays.begin(), overlays.end(), [&](const auto& o) {
                           return std::find(hidden.begin(), hidden.end(), o.first) != hidden.end();
                         })) + static_cast<int>(pinned.size());
    const std::string title = "Overlays (" + std::to_string(on_count) + ")";
    if (ui::icon_button("overlays", Icon::Eye, title.c_str(), Tone::Neutral)) ImGui::OpenPopup("##overlays");
    if (ImGui::IsItemHovered()) ui::tooltip("What the eye images keep drawing. Saved with the profile.");
    if (ImGui::BeginPopup("##overlays")) {
      auto section = [&](const char* heading, const auto& items, bool pins) {
        if (items.empty()) return;
        ImGui::PushStyleColor(ImGuiCol_Text, col::kTextDim);
        ImGui::TextUnformatted(heading);
        ImGui::PopStyleColor();
        for (const auto& [id, label] : items) {
          bool on = pins ? preview_pinned(id) : !overlay_hidden(id);
          ImGui::PushID(id.c_str());
          if (ImGui::Checkbox(label.c_str(), &on)) set_overlay_choice(pins ? "pinned" : "hidden", id, pins ? on : !on);
          ImGui::PopID();
        }
      };
      section("Found by the steps", overlays, false);
      if (!overlays.empty() && !previews.empty()) ImGui::Separator();
      section("Settings' previews, always", previews, true);
      ImGui::EndPopup();
    }
  }

  /// The top of the Eyes tab: one Auto threshold for both eyes, in the format of the Cameras tab's Center eyes (UI-SPEC 5.3). It is offered for
  /// the subject parameters in use that declare a command for it (ParamDesc::auto_command: the pupil threshold measured from the picture, the glint
  /// threshold put back to its usual level), whatever they are: each command once, with no setting named, which does every eye.
  void draw_eyes_top() {
    std::vector<std::string> commands;
    for (const auto& path : adjust_parameters()) {
      if (!in_use(path)) continue;
      const auto view = client_->settings();
      int i = view->index_of(path + eye_suffix(oi::Eye::Left));
      if (i < 0) i = view->index_of(path);
      if (i < 0) continue;
      const std::string& command = view->descriptors()[static_cast<std::size_t>(i)].auto_command;
      if (!command.empty() && std::find(commands.begin(), commands.end(), command) == commands.end()) commands.push_back(command);
    }
    if (commands.empty()) return;
    bool available = true;
    for (const auto& command : commands) available = available && can(command);
    if (ui::icon_button("auto_threshold", Icon::Eye, "Auto threshold", Tone::Primary, available)) measure_thresholds(commands);
    if (ImGui::IsItemHovered()) {
      ui::tooltip("Set both eyes' thresholds once. The pupil threshold is the gray level the pupil is found at in each eye's image now (an eye with no "
                  "pupil in its picture, a blink, keeps its value); the glint threshold goes back to its default, where a saturated glint is taken. They are not "
                  "followed afterwards: they stay settings, saved with the profile.");
    }
    ImGui::Spacing();
  }

  /// Auto threshold: every eye's setting measured, and where each was set (its value and the range of levels the pupil holds over); the eyes
  /// that could not be measured named with why (the others are set all the same).
  void measure_thresholds(const std::vector<std::string>& commands) {
    std::string done, failed;
    for (const auto& command : commands) {
      try {
        const oi::Json r = client_->call(command, oi::Json::object());
        for (const auto& one : r.at("settings")) {
          std::string who = one.value("eye", "") + " eye";
          if (one.value("view", 0) > 0) who += ", view " + std::to_string(one.value("view", 0) + 1);
          if (one.contains("error")) {
            failed += (failed.empty() ? "" : "; ") + one.value("label", "") + ", " + who + ": " + one.value("error", "");
          } else if (one.contains("value")) {
            const auto level = [&](const char* key) { return std::to_string(static_cast<int>(std::lround(one.at(key).get<double>()))); };
            done += (done.empty() ? "" : "; ") + one.value("label", "") + ", " + who + ": " + level("value");
            if (one.contains("level_low")) done += " (the same pupil from " + level("level_low") + " to " + level("level_high") + ")";
          }
        }
      } catch (const std::exception& e) {
        failed += (failed.empty() ? "" : "; ") + std::string(e.what());
      }
    }
    if (!done.empty()) notify("Set " + done, false);
    if (!failed.empty()) notify("Not measured: " + failed, true);
  }

  void draw_eyes_view(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    const auto views = views_list();
    const bool facing = std::get<std::string>(value_of("ui.eye_order")) != "by name";
    const oi::Eye order[2] = {facing ? oi::Eye::Right : oi::Eye::Left, facing ? oi::Eye::Left : oi::Eye::Right};
    // A column for each eye a camera sees (PLUGINS-SPEC 19.6); with none, both, to say so, unless
    // there's an image of both eyes together (a webcam network's strip): it's shown alone.
    std::vector<oi::Eye> shown;
    for (oi::Eye eye : order) {
      for (const auto& v : views) {
        if (v.eye == eye && !v.both) {
          shown.push_back(eye);
          break;
        }
      }
    }
    std::vector<int> together;  // views of both eyes at once
    for (int v = 0; v < static_cast<int>(views.size()); ++v) {
      if (views[static_cast<std::size_t>(v)].both) together.push_back(v);
    }
    const bool none = shown.empty();
    if (none && together.empty()) shown = {order[0], order[1]};
    const int columns = static_cast<int>(shown.size());
    const float gap = 16;
    const float col_w = (ImGui::GetContentRegionAvail().x - gap * static_cast<float>(std::max(columns, 1) - 1)) /
                        static_cast<float>(std::max(columns, 1));
    // The images take the room that is left over what is under them (measured last frame: eyes_chrome_h_); with every setting listed below, they take less, so the list has room.
    const float eyes_top_y = ImGui::GetCursorPosY();
    const float room_y = ImGui::GetContentRegionAvail().y;
    const float img_want = eyes_chrome_h_ > 0 ? room_y - eyes_chrome_h_ - 6.0f : room_y * 0.52f;
    const float img_h = std::clamp(img_want, 200.0f, std::max(200.0f, col_w * 0.75f));
    ShownPreview next_preview;

    // Images of both eyes together: the whole width, above the eyes' own.
    for (int v : together) {
      const oi::EyeRegion& m = views[static_cast<std::size_t>(v)];
      ImGui::PushID(1000 + v);
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
      ImGui::BeginChild("##both", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
      ImGui::PopStyleColor();
      const float w = ImGui::GetContentRegionAvail().x;
      const ImVec2 b0 = ImGui::GetCursorScreenPos();
      const ImVec2 box(w, std::clamp(w * 0.3f, 120.0f, img_h));
      ImGui::Dummy(box);
      draw_both_view_image(frames, sample, v, m, b0, box);
      ImGui::EndChild();
      ImGui::PopID();
      if (columns > 0) ImGui::Spacing();
    }

    for (int k = 0; k < columns; ++k) {
      const oi::Eye eye = shown[static_cast<std::size_t>(k)];
      const int e = oi::index(eye);
      if (k > 0) ImGui::SameLine(0, gap);
      ImGui::PushID(e);
      ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
      ImGui::BeginChild("##eye", ImVec2(col_w, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
      ImGui::PopStyleColor();
      // The eye's images, one per view, side by side.
      std::vector<int> mine;
      for (int v = 0; v < static_cast<int>(views.size()); ++v) {
        if (views[static_cast<std::size_t>(v)].eye == eye) mine.push_back(v);
      }
      const float inner = ImGui::GetContentRegionAvail().x;
      const int n = std::max<int>(1, static_cast<int>(mine.size()));
      const float vgap = 8;
      const float box_w = (inner - vgap * static_cast<float>(n - 1)) / static_cast<float>(n);
      const float box_h = n > 1 ? std::min(img_h, box_w * 0.75f) : img_h;
      const ImVec2 row0 = ImGui::GetCursorScreenPos();
      ImGui::Dummy(ImVec2(inner, box_h));
      if (mine.empty()) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const char* t = "No camera shows this eye. See Cameras.";
        const ImVec2 ts = ImGui::CalcTextSize(t);
        dl->AddText(ImVec2(row0.x + (inner - ts.x) * 0.5f, row0.y + box_h * 0.5f), col::kTextFaint, t);
      }
      for (std::size_t i = 0; i < mine.size(); ++i) {
        const oi::EyeRegion& m = views[static_cast<std::size_t>(mine[i])];
        const std::string label = mine.size() > 1 ? std::string(eye_name(eye)) + " · camera " + std::to_string(m.camera)
                                                  : std::string(eye_name(eye));
        const ImVec2 b0(row0.x + static_cast<float>(i) * (box_w + vgap), row0.y);
        draw_eye_view_image(frames, sample, eye, mine[i], static_cast<int>(i), m, b0, ImVec2(box_w, box_h), label);
      }
      ImGui::Spacing();

      // Subject parameters for this eye (UI-SPEC 5.3).
      const auto descs = client_->settings()->descriptors();
      const auto snap = client_->settings()->snapshot();
      auto label_of = [this](const std::string& path) { return subject_label(path); };
      if (mine.size() > 1) {
        // Several cameras on the eye: each its own settings, under its image (PLUGINS-SPEC 19.4).
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(vgap * 0.5f, 2));
        if (ImGui::BeginTable("##views", static_cast<int>(mine.size()), ImGuiTableFlags_SizingStretchSame)) {
          for (const auto& path : adjust_parameters()) {
            const int first = client_->settings()->index_of(path + eye_suffix(eye));
            if (!in_use(path) || first < 0) continue;  // shared: below
            const auto& first_d = descs[static_cast<std::size_t>(first)];
            if (later_part(first_d)) continue;  // drawn with its group's first part
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::AlignTextToFramePadding();
            ImGui::TextColored(col::vec(col::kTextDim), "%s", row_label(first_d, label_of(path)).c_str());
            if (!first_d.preview.empty()) {
              ImGui::SameLine(0, 8);
              draw_pin(path, first_d);
            }
            ImGui::TableNextRow();
            for (std::size_t i = 0; i < mine.size(); ++i) {
              ImGui::TableSetColumnIndex(static_cast<int>(i));
              const int idx = client_->settings()->index_of(path + oi::Settings::view_suffix(e, static_cast<int>(i)));
              if (idx < 0 || idx >= snap->size()) continue;  // declared when tracking starts
              const auto& d = descs[static_cast<std::size_t>(idx)];
              ImGui::PushID(idx);
              const bool locked = setting_locked(d);
              const oi::Value reset = reset_value(d);
              if (draw_setting_control(d, snap->value(idx), locked, !(snap->value(idx) == reset), reset)) {
                const int pi = client_->settings()->index_of(engaged_path_);
                if (pi >= 0 && !descs[static_cast<std::size_t>(pi)].preview.empty()) next_preview = {e, engaged_path_, mine[i]};
              }
              ImGui::PopID();
            }
          }
          ImGui::EndTable();
        }
        ImGui::PopStyleVar();
      } else if (ImGui::BeginTable("##subject", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.38f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.62f);
        for (const auto& path : adjust_parameters()) {
          if (!in_use(path)) continue;
          // Per-eye settings: this eye's value. Others (added by a profile): shared by both eyes.
          int idx = client_->settings()->index_of(path + eye_suffix(eye));
          const bool shared = idx < 0;
          if (shared) continue;  // shown once, below both eyes
          if (idx < 0 || idx >= snap->size()) continue;
          const auto& d = descs[static_cast<std::size_t>(idx)];
          if (draw_setting_row(d, snap->value(idx), label_of(path), [&] { draw_pin(path, d); })) {
            // A group's preview is its part in use (the handle last moved).
            const int pi = client_->settings()->index_of(engaged_path_);
            if (pi >= 0 && !descs[static_cast<std::size_t>(pi)].preview.empty()) {
              next_preview = {e, engaged_path_, mine.empty() ? -1 : mine[0]};
            }
          }
        }
        ImGui::EndTable();
      }
      ImGui::Spacing();
      if (mine.size() > 1) {
        if (ui::icon_button("same", Icon::None, "Same for all its cameras", Tone::Ghost)) copy_to_views(eye, mine.size());
        if (ImGui::IsItemHovered()) ui::tooltip("Give this eye's other cameras the first camera's subject parameters.");
      }
      ImGui::EndChild();
      ImGui::PopID();
    }
    // Subject parameters that aren't per eye (a webcam's face settings): once, below both eyes.
    {
      const auto descs = client_->settings()->descriptors();
      const auto snap = client_->settings()->snapshot();
      std::vector<int> shared;
      for (const auto& path : adjust_parameters()) {
        if (!in_use(path) || client_->settings()->index_of(path + ".left") >= 0) continue;
        const int idx = client_->settings()->index_of(path);
        if (idx >= 0 && idx < snap->size()) shared.push_back(idx);
      }
      if (!shared.empty()) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
        ImGui::BeginChild("##shared", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
        ImGui::PopStyleColor();
        if (ImGui::BeginTable("##sharedrows", 2, ImGuiTableFlags_SizingStretchProp)) {
          ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.19f);
          ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.81f);
          for (int idx : shared) {
            const auto& d = descs[static_cast<std::size_t>(idx)];
            draw_setting_row(d, snap->value(idx), humanize(d.path.substr(d.path.rfind('.') + 1)));
          }
          ImGui::EndTable();
        }
        ImGui::EndChild();
      }
    }
    // The row under the eyes: what the images draw, copying one eye's subject parameters to the other, the pipeline.
    ImGui::Spacing();
    const float switch_y = ImGui::GetCursorPosY();
    // What the images keep drawing, beside it: no row of its own, so the images keep their room.
    ImGui::SetCursorPosY(switch_y);
    draw_overlay_choices();
    // Copying one eye's subject parameters to the other: two buttons, one for each way, on this row.
    if (columns > 1) {
      for (const bool left_to_right : {true, false}) {
        const oi::Eye from = left_to_right ? oi::Eye::Left : oi::Eye::Right;
        const oi::Eye to = left_to_right ? oi::Eye::Right : oi::Eye::Left;
        ImGui::SameLine(0, 8);
        ImGui::SetCursorPosY(switch_y);
        if (ui::icon_button(left_to_right ? "copy_lr" : "copy_rl", Icon::None, left_to_right ? "Copy left to right" : "Copy right to left", Tone::Neutral)) {
          copy_subject_parameters(from, to);
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Give the %s eye the same subject parameters as the %s.", eye_name(to), eye_name(from));
      }
    }
    // What is under the images, for the next frame. The eye panels are auto-sized children: they have the height of the last frame's content, so what is measured
    // here holds the images of the LAST frame (eyes_img_h_), not this one's: taking this frame's off would make the images' height a feedback with a period of six frames.
    if (eyes_img_h_ > 0) eyes_chrome_h_ = std::max(0.0f, ImGui::GetCursorPosY() - eyes_top_y - eyes_img_h_);
    eyes_img_h_ = img_h;
    preview_ = next_preview;
    if (!forced_preview_.empty() && preview_.eye < 0) preview_ = forced_preview(oi::Eye::Right);

  }


  /// A subject parameter's label: the one its step declares ("Pupil threshold"), for its base path.
  std::string subject_label(const std::string& path) {
    const auto view = client_->settings();
    int i = view->index_of(path);
    if (i < 0) i = view->index_of(path + ".left");
    if (i < 0 || i >= static_cast<int>(view->descriptors().size())) return humanize(path.substr(path.rfind('.') + 1));
    return humanize(view->descriptors()[static_cast<std::size_t>(i)].label);
  }

  // ---- Settings, Tracking (UI-SPEC 13.2): every setting of what's in use, by what people change ----

  struct AllRow {
    std::string label;
    std::vector<int> idx;  // one setting; in This subject, one per eye as shown
  };
  struct AllBlock {
    std::string title, subtitle;
    int level = 0;     // 0 a group (This subject…), 1 a block in it (a camera, a step), 2 inside that
    std::string step;  // a step's ID: Show in Data pipeline
    bool eyes = false;
    std::vector<AllRow> rows;
    std::string role;  // in Rig: "source", "camera", or empty (the source's card shows those two)
  };

  /// The tab's groups and blocks, each setting in one place; from what the engine says (the
  /// subject parameters, the source's cameras, the steps in use, the sections), never by plugin.
  std::vector<AllBlock> all_settings_blocks() {
    std::vector<AllBlock> out;
    const auto view = client_->settings();
    const auto& descs = view->descriptors();
    const int n = std::min<int>(static_cast<int>(descs.size()), view->snapshot()->size());
    std::vector<char> placed(static_cast<std::size_t>(std::max(n, 0)), 0);
    auto at = [&](int i) -> const oi::ParamDesc& { return descs[static_cast<std::size_t>(i)]; };
    auto mark = [&](int i) {
      placed[static_cast<std::size_t>(i)] = 1;
      if (const auto& g = at(i).group) {
        for (const auto& part : g->parts) {
          const int j = view->index_of(part.second);
          if (j >= 0 && j < n) placed[static_cast<std::size_t>(j)] = 1;
        }
      }
    };
    auto own_label = [&](int i) {
      const auto& d = at(i);
      return humanize(d.label.empty() ? d.path.substr(d.path.rfind('.') + 1) : d.label);
    };
    // A setting into a block, once; a group by its first part.
    auto take = [&](AllBlock& b, int i, const std::string& label) {
      if (i < 0 || i >= n || placed[static_cast<std::size_t>(i)] || !in_use(at(i).path)) return;
      mark(i);
      int row = i;
      if (later_part(at(i))) row = view->index_of(at(i).group->parts.front().second);
      if (row >= 0 && row < n) b.rows.push_back({row_label(at(row), label), {row}});
    };
    auto starts = [](const std::string& s, const std::string& p) { return s.rfind(p, 0) == 0; };

    // This subject: the subject parameters, the eyes side by side as the Eyes tab shows them.
    const oi::Value order = value_of("ui.eye_order");
    const bool facing = !std::holds_alternative<std::string>(order) || std::get<std::string>(order) != "by name";
    const oi::Eye shown[2] = {facing ? oi::Eye::Right : oi::Eye::Left, facing ? oi::Eye::Left : oi::Eye::Right};
    AllBlock subject{"This subject", "", 0, "", true, {}};
    for (const auto& path : adjust_parameters()) {
      if (!in_use(path)) continue;
      const int a = view->index_of(path + eye_suffix(shown[0]));
      const int b = view->index_of(path + eye_suffix(shown[1]));
      if (a >= 0 && b >= 0 && a < n && b < n) {
        if (placed[static_cast<std::size_t>(a)]) continue;  // a group's later part, with its first
        for (int i = 0; i < n; ++i) {
          if (at(i).base == path) mark(i);  // every eye and view of it
        }
        if (later_part(at(a))) continue;
        subject.rows.push_back({row_label(at(a), subject_label(path)), {a, b}});
      } else {
        const int i = view->index_of(path);
        take(subject, i, i >= 0 ? subject_label(path) : std::string());
      }
    }
    out.push_back(std::move(subject));

    // A group: its header, then its blocks, only when one of them has rows.
    auto group = [&](const char* title, std::vector<AllBlock> blocks) {
      bool any = false;
      for (const auto& b : blocks) any = any || !b.rows.empty();
      if (!any) return;
      out.push_back({title, "", 0, "", false, {}, ""});
      for (auto& b : blocks) {
        if (!b.rows.empty()) out.push_back(std::move(b));
      }
    };

    // Rig (the PI, 2026-11-14): the source, each camera (what it sees, the eye regions, its
    // controls, its place and lens), the eyes and lights, the screen: as Settings, Rig has them.
    std::vector<AllBlock> rig;
    const std::string src = source_prefix();
    auto camera_of = [&](const std::string& path) -> int {  // <the source's address>camera<N>.…: N
      if (!starts(path, src + "camera")) return -1;
      std::size_t k = src.size() + 6, e = k;
      while (e < path.size() && std::isdigit(static_cast<unsigned char>(path[e]))) ++e;
      return e > k && e < path.size() && path[e] == '.' ? std::stoi(path.substr(k, e - k)) : -1;
    };
    {
      std::string title = source_title(stats_.source);
      if (!title.empty()) title[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(title[0])));
      AllBlock source{title, "the source", 1, "", false, {}, "source"};
      for (int i = 0; i < n; ++i) {
        if (starts(at(i).path, src) && camera_of(at(i).path) < 0) take(source, i, own_label(i));
      }
      rig.push_back(std::move(source));
    }
    const auto cams = cameras();
    const auto mapping = eye_mapping();
    for (std::size_t c = 0; c < cams.size(); ++c) {
      const std::string sees_path = oi::camera_sees_path(static_cast<int>(c));
      const oi::Value sees = value_of(sees_path);
      std::string subtitle = std::holds_alternative<std::string>(sees) ? "sees " + std::get<std::string>(sees) : std::string();
      if (cams[c].width > 0) {
        subtitle += (subtitle.empty() ? "" : " \xC2\xB7 ") + std::string("sensor ") + std::to_string(cams[c].width) + " \xC3\x97 " +
                    std::to_string(cams[c].height);
      }
      AllBlock cam{"Camera " + std::to_string(c), subtitle, 1, "", false, {}, "camera"};
      take(cam, view->index_of(sees_path), own_label(view->index_of(sees_path)));  // what it sees, first
      for (oi::Eye eye : oi::kEyes) {
        if (mapping[static_cast<std::size_t>(oi::index(eye))].camera == static_cast<int>(c)) {
          take(cam, view->index_of(std::string("eyes.") + oi::to_string(eye) + ".x"), "Eye region");
        }
      }
      for (int i = 0; i < n; ++i) {
        if (camera_of(at(i).path) == static_cast<int>(c)) take(cam, i, own_label(i));
      }
      rig.push_back(std::move(cam));
      AllBlock lens{"Place and lens", "", 2, "", false, {}, ""};
      for (int i = 0; i < n; ++i) {
        if (starts(at(i).path, "rig.camera" + std::to_string(c) + ".")) take(lens, i, own_label(i));
      }
      rig.push_back(std::move(lens));
    }
    {
      AllBlock shared{"Eyes and lights", "", 1, "", false, {}, ""};
      for (int i = 0; i < n; ++i) {
        if (starts(at(i).path, "rig.") && !starts(at(i).path, "rig.camera") && !starts(at(i).path, "rig.screen.")) {
          take(shared, i, own_label(i));
        }
      }
      rig.push_back(std::move(shared));
      AllBlock screen{"Screen", "where the calibration targets are shown", 1, "", false, {}, ""};
      for (int i = 0; i < n; ++i) {
        if (starts(at(i).path, "rig.screen.")) take(screen, i, own_label(i));
      }
      rig.push_back(std::move(screen));
    }
    group("Rig", std::move(rig));

    // The steps: calibration's, the tracking steps (the whole frame's, the eyes'), the analysis
    // steps, each in the order they run.
    const std::vector<StepView> steps = steps_in_use();
    std::map<std::string, std::string> owners;  // a shared setting: the last step that has it
    for (const auto& st : steps) {
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("settings")) continue;
      for (const auto& set : (*e)["settings"]) {
        const std::string path = step_path(st, set.value("path", ""));
        if (path.rfind(step_prefix(st), 0) != 0) owners[path] = st.id;
      }
    }
    // A step's block, then one under it for each folder of its own settings that holds two or more
    // (calibration.gaze.eye_model.prior.*): titled after the folder, with what the step says it is.
    auto step_blocks = [&](const StepView& st) {
      const oi::Json* e = catalog_entry(st.component);
      std::string name = e ? e->value("name", st.component) : st.component;
      if (st.id != st.component) name += " (" + st.id + ")";
      std::vector<AllBlock> blocks;
      blocks.push_back({name, e ? e->value("summary", std::string()) : std::string(), 1, st.id, false, {}, ""});
      if (!e || !e->contains("settings")) return blocks;
      const std::string own = step_prefix(st);
      const std::set<std::string> folders_held = step_folders(st, *e);
      std::map<std::string, std::size_t> block_of;  // a folder's block
      for (const auto& set : (*e)["settings"]) {
        const std::string path = step_path(st, set.value("path", ""));
        if (path.rfind(own, 0) != 0) {
          const auto it = owners.find(path);
          if (it != owners.end() && it->second != st.id) continue;
        }
        if (set.value("per_eye", false)) {
          for (const char* eye : {"left", "right"}) {
            const int i = view->index_of(path + "." + eye);
            if (i >= 0) take(blocks[0], i, own_label(i) + ", " + eye);
          }
          continue;
        }
        const int i = view->index_of(path);
        if (i < 0) continue;
        const std::string folder = step_folder(st, path);
        if (folders_held.count(folder) == 0) {
          take(blocks[0], i, own_label(i));
          continue;
        }
        auto [at_block, fresh] = block_of.try_emplace(folder, blocks.size());
        if (fresh) {
          const oi::Json folders = e->value("setting_folders", oi::Json::object());
          blocks.push_back({humanize(folder), folders.value(folder, std::string()), 2, "", false, {}, ""});
        }
        take(blocks[at_block->second], i, own_label(i));
      }
      return blocks;
    };
    auto steps_of = [&](std::initializer_list<const char*> lists) {
      std::vector<AllBlock> blocks;
      for (const auto& st : steps) {
        for (const char* l : lists) {
          if (st.list != l) continue;
          for (auto& b : step_blocks(st)) blocks.push_back(std::move(b));
        }
      }
      return blocks;
    };
    group("Calibration", steps_of({"calibration"}));
    group("Tracking steps", steps_of({"frameset", "eye"}));
    group("Analysis steps", steps_of({"analysis"}));

    // Anything not placed yet, by section, so a search always finds it; but not the System tab's
    // (recording, engine, remote control, interface): it has its own tab (the PI, 2026-11-14).
    std::map<std::pair<int, std::string>, AllBlock> other;
    for (int i = 0; i < n; ++i) {
      if (placed[static_cast<std::size_t>(i)] || !in_use(at(i).path)) continue;
      const Section sec = section_of(at(i).path);
      if (sec.tab == Tab::System || sec.tab == Tab::Recording) continue;
      auto& b = other[{section_order(sec), sec.prefix}];
      b.title = sec.title;
      b.level = 1;
      std::string label = at(i).path.substr(std::min(sec.prefix.size(), at(i).path.size()));
      take(b, i, humanize(label.empty() ? at(i).path : label));
    }
    std::vector<AllBlock> others;
    for (auto& [key, b] : other) others.push_back(std::move(b));
    group("Other", std::move(others));
    return out;
  }

  /// The Eyes tab's Advanced drawer (UI-SPEC 5.1): every setting of the tracking steps in use (the whole frame's and the eyes'), step by
  /// step as the Settings view has them, without the subject parameters already under each eye. The drawer scrolls by itself, so the
  /// eyes stay in view.
  void draw_adjust_all() {
    // The steps these settings belong to: Settings at the profile's Data pipeline.
    if (ui::icon_button("edit_pipeline", Icon::None, "Edit data pipeline", Tone::Neutral)) open_settings(static_cast<int>(Tab::Processing));
    if (ImGui::IsItemHovered()) ui::tooltip("Open Settings at the profile's Data pipeline: the steps, and every setting of them.");
    ImGui::SameLine(0, 10);
    ImGui::AlignTextToFramePadding();
    ui::caption("%s", "Add or remove processing steps, and see every setting of them.");
    ImGui::Spacing();
    std::map<std::string, std::string> lists;  // step ID → its list
    for (const auto& st : steps_in_use()) lists[st.id] = st.list;
    std::vector<AllBlock> blocks;
    for (auto& b : all_settings_blocks()) {
      const auto it = lists.find(b.step);
      if (b.level == 1 && it != lists.end() && (it->second == "frameset" || it->second == "eye") && !b.rows.empty()) {
        blocks.push_back(std::move(b));
      }
    }
    if (blocks.empty()) ui::caption("%s", "The tracking steps have no other settings.");
    // Two columns, as even as they can be.
    int total = 0;
    for (const auto& b : blocks) total += static_cast<int>(b.rows.size()) + 2;
    std::size_t split = blocks.size();
    if (ImGui::GetContentRegionAvail().x >= 1000.0f && blocks.size() > 1) {
      int left = 0, best = total;
      for (std::size_t k = 1; k < blocks.size(); ++k) {
        left += static_cast<int>(blocks[k - 1].rows.size()) + 2;
        if (std::max(left, total - left) < best) {
          best = std::max(left, total - left);
          split = k;
        }
      }
    }
    auto draw = [&](std::size_t b0, std::size_t b1) {
      for (std::size_t b = b0; b < b1; ++b) {
        ImGui::PushID(static_cast<int>(b));
        ui::group_header(blocks[b].title.c_str(), b == b0);
        if (!blocks[b].subtitle.empty()) ui::caption("%s", blocks[b].subtitle.c_str());
        draw_all_rows(blocks[b], std::vector<char>(blocks[b].rows.size(), 1));
        ImGui::PopID();
      }
    };
    if (split < blocks.size() && ImGui::BeginTable("##adjustcols", 2, ImGuiTableFlags_SizingStretchSame)) {
      ImGui::TableNextRow();
      ImGui::TableSetColumnIndex(0);
      draw(0, split);
      ImGui::TableSetColumnIndex(1);
      draw(split, blocks.size());
      ImGui::EndTable();
    } else {
      draw(0, blocks.size());
    }
  }

  /// A block's rows: a setting's (or a group's) row, or in This subject one control per eye.
  void draw_all_rows(const AllBlock& blk, const std::vector<char>& show) {
    bool any = false;
    for (char c : show) any = any || c;
    if (!any) return;
    const auto view = client_->settings();
    const auto& descs = view->descriptors();
    const auto snap = view->snapshot();
    if (blk.eyes) {
      const oi::Value order = value_of("ui.eye_order");
      const bool facing = !std::holds_alternative<std::string>(order) || std::get<std::string>(order) != "by name";
      const oi::Eye shown[2] = {facing ? oi::Eye::Right : oi::Eye::Left, facing ? oi::Eye::Left : oi::Eye::Right};
      if (ImGui::BeginTable("##eyes", 3, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.26f);
        ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 0.37f);
        ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch, 0.37f);
        ImGui::TableNextRow();
        for (int k = 0; k < 2; ++k) {
          ImGui::TableSetColumnIndex(1 + k);
          ImGui::TextColored(col::vec(eye_color(shown[k])), "%s", eye_name(shown[k]));
        }
        for (std::size_t r = 0; r < blk.rows.size(); ++r) {
          if (!show[r]) continue;
          const AllRow& row = blk.rows[r];
          ImGui::PushID(static_cast<int>(r));
          ImGui::TableNextRow();
          ImGui::TableSetColumnIndex(0);
          ImGui::AlignTextToFramePadding();
          ImGui::TextColored(col::vec(col::kTextDim), "%s", row.label.c_str());
          for (std::size_t k = 0; k < row.idx.size() && k < 2; ++k) {
            ImGui::TableSetColumnIndex(1 + static_cast<int>(k));
            ImGui::PushID(static_cast<int>(k));
            const auto& d = descs[static_cast<std::size_t>(row.idx[k])];
            const bool locked = setting_locked(d);
            const oi::Value reset = reset_value(d);
            draw_setting_control(d, snap->value(row.idx[k]), locked, !(snap->value(row.idx[k]) == reset), reset);
            ImGui::PopID();
          }
          ImGui::PopID();
        }
        ImGui::EndTable();
      }
      if (!all_changed_only_ && all_filter_[0] == 0) {
        for (int k = 0; k < 2; ++k) {
          const oi::Eye from = shown[k], to = shown[1 - k];
          const std::string label = std::string("Copy ") + oi::to_string(from) + " eye to " +
                                    oi::to_string(to);
          if (k > 0) ImGui::SameLine();
          ImGui::PushID(k);
          if (ui::icon_button("copy", Icon::None, label.c_str(), Tone::Ghost)) copy_subject_parameters(from, to);
          ImGui::PopID();
        }
      }
      return;
    }
    if (!ImGui::BeginTable("##rows", 2, ImGuiTableFlags_SizingStretchProp)) return;
    ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.32f);
    ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.68f);
    for (std::size_t r = 0; r < blk.rows.size(); ++r) {
      if (!show[r] || blk.rows[r].idx.empty()) continue;
      const int i = blk.rows[r].idx[0];
      draw_setting_row(descs[static_cast<std::size_t>(i)], snap->value(i), blk.rows[r].label);
    }
    ImGui::EndTable();
  }

  /// Advanced settings (UI-SPEC 5.5): a window of its own, so the eyes stay in view.
  /// Settings (UI-SPEC 4, 5.5): one window, three tabs. Profile: load, save, rename, delete.
  /// OpenIris: which components are in use (source, pipeline, analysis) and OpenIris's own settings.
  /// Plugins: each plugin's settings. It can be moved out of the main window.
  void draw_settings_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    // Wide enough for every tab's name and a few columns of the Tracking diagram.
    const float settings_w = std::min(1320.0f, vp->WorkSize.x - 40);
    ImGui::SetNextWindowSize(ImVec2(settings_w, vp->WorkSize.y * 0.86f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - settings_w - 20, vp->WorkPos.y + 70), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSizeConstraints(ImVec2(620, 300), ImVec2(FLT_MAX, FLT_MAX));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("Settings", &show_settings_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
      if (ImGui::BeginTabBar("##settings", ImGuiTabBarFlags_FittingPolicyResizeDown)) {
        // A view of the profile asked for (the sources are part of the pipeline) opens the Profile tab
        // on it; Recording's settings are in System.
        int asked = settings_tab_request_;
        switch (static_cast<Tab>(asked)) {
          case Tab::Rig:
          case Tab::EyeModel:
          case Tab::Processing:
          case Tab::Details:
            profile_view_ = static_cast<Tab>(asked);
            asked = static_cast<int>(Tab::Active);
            break;
          case Tab::Acquiring:
            profile_view_ = Tab::Processing;
            asked = static_cast<int>(Tab::Active);
            break;
          case Tab::Recording:
            asked = static_cast<int>(Tab::System);
            break;
          default:
            break;
        }
        for (std::size_t k = 0; k < std::size(kShownTabs); ++k) {
          const int i = static_cast<int>(kShownTabs[k]);
          const ImGuiTabItemFlags f = asked == i ? ImGuiTabItemFlags_SetSelected : 0;
          if (!ImGui::BeginTabItem(kShownTabNames[k], nullptr, f)) continue;
          if (settings_last_tab_ != i) profile_view_shown_ = Tab::Active;  // back on Active profile: its view takes the keys again
          settings_last_tab_ = i;
          ImGui::BeginChild("##tab");
          draw_settings_tab(kShownTabs[k]);
          ImGui::EndChild();
          ImGui::EndTabItem();
        }
        settings_tab_request_ = -1;
        ImGui::EndTabBar();
      }
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }

  void open_settings(int tab) {
    show_settings_ = true;
    settings_tab_request_ = tab;
    if (tab == static_cast<int>(Tab::Acquiring)) selected_step_ = "camera";  // the source's box
  }

  void draw_settings_tab(Tab tab) {
    const bool can_change = idle() && !busy_;
    // The steps change while tracking too (the live side is made again for them); not while recording or calibrating.
    const bool can_edit_steps = can_change || (stats_.state == oi::State::Tracking && !busy_);
    switch (tab) {
      case Tab::Profiles:
        draw_profiles_tab();
        return;
      case Tab::Active:
        draw_active_profile_tab();
        return;
      case Tab::Acquiring:
      case Tab::Processing:
        draw_tracking_steps(can_change, can_edit_steps);
        return;
      case Tab::Plugins:
        draw_plugins_tab(can_change);
        return;
      case Tab::Rig:
        draw_rig_tab(can_change);
        return;
      case Tab::EyeModel:
        draw_eye_model_tab();
        return;
      case Tab::Details:
        draw_profile_details();
        return;
      case Tab::Recording:
      case Tab::System:
        // Recording's settings first: what it saves and where; then the engine, remote control…
        draw_settings_list(Tab::System, Tab::Recording);
        draw_display_card();
        return;
    }
  }

  /// The plugins found, on or off (plugins.list, cheap), once a frame; when which are on changes,
  /// here or from another interface, what they declare is read again (components.describe), so every
  /// list of choices follows at once (PLUGINS-SPEC 21.3).
  void refresh_plugins() {
    const auto list = client_->query("plugins.list");
    if (!list || !list->is_array()) return;
    plugin_modules_ = *list;
    std::string on;
    for (const auto& m : plugin_modules_) on += m.value("name", "") + (m.value("on", true) ? "+" : "-") + m.value("status", "") + ";";
    if (components_described_ != nullptr && on == plugins_on_) return;
    const auto d = client_->query("components.describe");
    if (!d || !d->is_object() || !d->contains("components")) return;
    const bool again = components_described_ != nullptr;
    components_described_ = d;
    plugins_on_ = on;
    component_catalog_ = d->at("components");
    component_kinds_ = d->value("kinds", oi::Json::array());
    if (again) read_capabilities();  // the sources plugins give
  }
  /// Every component that's on: what it reads and produces, its settings (components.describe).
  const oi::Json& catalog() {
    if (components_described_ == nullptr) refresh_plugins();
    return component_catalog_;
  }
  /// The kinds of components, in the order frames go through them, with what each means.
  const oi::Json& kinds() {
    if (components_described_ == nullptr) refresh_plugins();
    return component_kinds_;
  }
  /// The plugins found, on or off (plugins.list).
  const oi::Json& plugin_modules() {
    if (components_described_ == nullptr) refresh_plugins();
    return plugin_modules_;
  }
  /// A plugin's title, for people ("Varjo headsets").
  std::string plugin_title(const std::string& name) {
    for (const auto& m : plugin_modules()) {
      if (m.value("name", "") == name) return m.value("title", name);
    }
    return name;
  }
  /// The engine's output definitions (outputs.describe), read once.
  const oi::Json& output_definitions() {
    if (output_definitions_.is_null()) {
      output_definitions_ = client_->query("outputs.describe")->at("definitions");
      if (!output_definitions_.is_array()) output_definitions_ = oi::Json::array();
    }
    return output_definitions_;
  }
  const oi::Json* kind_entry(const std::string& kind) {
    for (const auto& k : kinds()) {
      if (k.value("kind", "") == kind) return &k;
    }
    return nullptr;
  }
  const oi::Json* catalog_entry(const std::string& id) {
    for (const auto& p : catalog()) {
      if (p.value("id", "") == id) return &p;
    }
    return nullptr;
  }

  // ---- The pipeline as a data flow (UI-SPEC 4) ----
  // Components declare what they read and produce by ID (PLUGINS-SPEC 2), so the connections follow
  // from which components are in use: nobody draws them by hand.

  /// The outputs a recording can keep or leave out (PLUGINS-SPEC 3.8): every measure (columns), and
  /// the eyes' regions (their corners). Events and models are always kept.
  bool recordable(const std::string& id) {
    const std::string kind = output_kind(id);
    return kind == "measure" || kind == "region";
  }
  /// Whether recordings keep an output: the record list (PLUGINS-SPEC 3.8); events and models are
  /// always kept.
  bool recorded(const std::string& id) {
    if (id.rfind("event/", 0) == 0 || is_model(id)) return true;
    return recordable(id) && oi::record_list_has(record_outputs(), id);
  }
  /// Records an output or stops recording it (from the next recording). A list that was
  /// everything ("*") becomes the explicit list of what the components in use produce, less this one.
  void set_recorded(const std::string& id, bool on) {
    std::vector<std::string> list;
    std::set<std::string> all;
    for (const auto& o : produced_outputs()) {
      if (recordable(o)) all.insert(o);
    }
    for (const auto& o : all) {
      const bool keep = o == id ? on : oi::record_list_has(record_outputs(), o);
      if (keep) list.push_back(o);
    }
    if (list.size() == all.size()) list = {"*"};
    run("recording.outputs", {{"outputs", list}});
  }

  /// Sinks (PLUGINS-SPEC 3.8, consumers): where outputs go. Drawn as boxes at the end of the
  /// diagram, without lines (too many); each output has a dot of the color of each sink that takes it.
  struct Sink {
    const char* id;
    const char* name;
    ImU32 color;
    const char* help;
  };
  static const std::vector<Sink>& sinks() {
    static const std::vector<Sink> s = {
        {"recording", "Samples file", col::kRecord,
         "A recording's samples: one row per frame, a column per measure kept."},
        {"events", "Events file", col::rgb(0xFF6FB5),
         "A recording's events, in their own file with their time: saccades, blinks, calibration steps, commands, "
         "settings changes, and what stimulus programs send. Always kept."},
        {"video", "Camera videos", col::rgb(0x2EC4B6),
         "Each camera's frames, while recording: what lets a session be tracked again. Uncompressed .avi by "
         "default (lossless, video players open it), OpenIris's own .oivid for cameras faster than the disk, or "
         "standard videos (.mkv, .mp4) through ffmpeg."},
        {"monitor", "Monitor", col::kGood, "What the Monitor tab's panels plot."},
        {"remote", "Remote clients", col::rgb(0xB17DFF),
         "Programs connected through JSON-RPC or shared memory: every measure and event, as samples and events."},
    };
    return s;
  }
  /// Whether a sink takes an output. `from_source`: the source's output (camera videos record the
  /// cameras' frames, not eye images a step cuts out of them).
  bool sink_takes(const std::string& sink, const std::string& id, bool from_source = false) {
    // A column in every sample: measures. Models (and the rig) are kept once, in the session's file.
    if (sink == "recording") return recorded(id) && id.rfind("event/", 0) != 0 && !is_model(id);
    if (sink == "events") return id.rfind("event/", 0) == 0;
    if (sink == "video") {
      // The frames' luminance: every image the source gives but their colors, which no video keeps yet
      // (file-formats.md, "Color isn't recorded yet").
      const oi::Value v = value_of("recording.raw_video");
      const auto* on = std::get_if<bool>(&v);
      return on && *on && from_source && output_kind(id) == "image" && id != oi::out::ImageColor::kId;
    }
    // Every measure and the eyes' regions, in the samples; every event.
    if (sink == "remote") return output_kind(id) == "measure" || output_kind(id) == "region" || id.rfind("event/", 0) == 0;
    if (sink == "monitor") {
      const auto panels = monitor_panels();
      for (const auto& p : panels) {
        if (id == p.substr(0, p.find(':'))) return true;  // "oi/eye/angles:h" plots oi/eye/angles
      }
      // Saccades and blinks are shaded on every panel.
      return !panels.empty() && (id.rfind("event/saccade", 0) == 0 || id.rfind("event/blink", 0) == 0);
    }
    return false;
  }

  /// What an output is, as its definition says (PLUGINS-SPEC 25.2): "measure", "model", "image" or "region"; empty for
  /// an ID with no definition (an event's type, which has none yet). Never read from the ID.
  std::string output_kind(const std::string& id) {
    const oi::Json* d = output_definition(id);
    return d != nullptr ? d->value("kind", "") : std::string();
  }
  /// A model (PLUGINS-SPEC 8.2): fixed until it's fitted again, not in every sample.
  bool is_model(const std::string& id) { return output_kind(id) == "model"; }

  /// A name people read for an output ID.
  std::string output_name(const std::string& id) {
    if (const oi::Json* d = output_definition(id)) return d->value("name", id);
    if (id.rfind("event/", 0) == 0) return humanize(id.substr(6));
    return humanize(id);
  }


  FlowNode flow_node(const std::string& id, FlowKind kind, int order, const std::string& component = "") {
    FlowNode n;
    n.id = id;
    n.component = component.empty() ? id : component;
    n.kind = kind;
    n.order = order;
    const oi::Json* e = catalog_entry(n.component);
    n.name = e ? e->value("name", n.component) : n.component;
    if (n.id != n.component) n.name += " (" + n.id + ")";
    if (e) {
      for (const auto& i : e->value("inputs", oi::Json::array())) n.inputs.push_back({i.value("id", ""), i.value("required", true)});
      for (const auto& o : e->value("outputs", oi::Json::array())) n.outputs.push_back({o.value("id", ""), true});
    }
    return n;
  }

  // The order steps run in (PLUGINS-SPEC 18.4), for the diagram: frame-set steps from 1, eye
  // steps from kFirstEyeOrder, calibrations from 60, analysis from 100, each list in the order
  // the engine runs it.
  static constexpr int kFirstEyeOrder = 20;
  static constexpr int kAheadOrder = 80;  // eye steps that read ahead: after the calibrations
  static int list_base(const std::string& list) {
    return list == "frameset" ? 1 : list == "eye" ? kFirstEyeOrder : list == "calibration" ? 60 : 100;
  }
  /// Where the list after the one a box at `order` is in starts: what it may read runs before.
  static int next_list_base(int order) {
    return order < kFirstEyeOrder ? kFirstEyeOrder : order < 60 ? 60 : order < 100 ? 100 : 100000;
  }
  /// A step's box, with its connections.
  FlowNode step_node(const StepView& s, int position) {
    const FlowKind kind = s.list == "frameset" ? FlowKind::FrameSet
                          : s.list == "eye"    ? FlowKind::Eye
                          : s.list == "calibration" ? FlowKind::Calibrated
                                                    : FlowKind::Analysis;
    // A step that reads ahead runs after the calibrations (it may read gaze), on its own thread,
    // behind the live path: in the band after each sample, before the analysis.
    FlowNode n = flow_node(s.id, kind, (s.reads_ahead ? kAheadOrder : list_base(s.list)) + position, s.component);
    n.steps = true;
    if (s.list == "analysis") n.lane = 2;  // its own band: its own thread, after each sample
    if (s.reads_ahead) {
      n.lane = 2;
      n.reads_ahead = true;
      n.lookahead_ms = s.lookahead_ms;
      n.delay_ms = s.delay_ms;
      n.reprocessing_ms = s.reprocessing_ms;
    }
    for (const auto& i : s.inputs) n.from[i.id] = i.from;
    n.unavailable = s.missing;
    return n;
  }

  /// The calibrations in use, two boxes each (UI-SPEC 4): on top, its every-frame part, the
  /// measures to calibrated data with the model in effect; under it, dashed, what fits that model,
  /// its procedures together in one box (1 target, a grid of targets), run from the Calibrate tab,
  /// reading what they declare. The models the procedures make are the fit box's outputs; the
  /// cameras' model is the source's (the camera box's). A model they read that no box makes (one
  /// loaded with a calibration record whose step isn't in the profile) is a box of its own at the start
  /// of the band. Every model's state is as the core lists it.
  void add_calibration_nodes(std::vector<FlowNode>& nodes) {
    std::map<std::string, std::string> state;  // model → "fitted 10:42", "typed in"…
    const oi::Json listed = calibration_list();
    for (const auto& m : listed.value("models", oi::Json::array())) {
      const std::string id = m.value("id", ""), src = m.value("source", "");
      state[id] = src == "fitted" ? "fitted " + m.value("time", "") : src;
    }
    auto state_of = [&](const std::string& id) { return state.count(id) ? state[id] : std::string("none yet"); };
    auto has = [](const std::vector<FlowPort>& ports, const std::string& id) {
      return std::any_of(ports.begin(), ports.end(), [&](const FlowPort& p) { return p.id == id; });
    };
    const std::size_t first = nodes.size();
    int position = 0;
    for (const auto& c : steps_in("calibration")) {
      FlowNode top = step_node(c, position++);
      top.lane = 3;  // every frame, after the eyes: in the top row, in calibration's color
      for (const auto& in : top.inputs) {
        if (is_model(in.id)) top.model_state[in.id] = state_of(in.id);
      }
      const oi::Json* e = catalog_entry(c.component);
      const oi::Json procs = e != nullptr ? e->value("procedures", oi::Json::array()) : oi::Json::array();
      if (procs.empty()) {
        nodes.push_back(std::move(top));
        continue;
      }
      // The models its procedures fit are the fit box's outputs; the step applies them every frame.
      for (auto it = top.outputs.begin(); it != top.outputs.end();) {
        if (!is_model(it->id)) {
          ++it;
          continue;
        }
        top.inputs.push_back({it->id, true});
        top.model_state[it->id] = state_of(it->id);
        it = top.outputs.erase(it);
      }
      FlowNode fit;
      fit.id = c.id + "#fit";
      fit.kind = FlowKind::Calibrated;
      fit.lane = 1;
      fit.steps = true;  // it collects what its calibration step reads: the same connections
      fit.from = top.from;
      std::string names;
      for (const auto& pc : procs) {
        std::string name = pc.value("name", pc.value("id", ""));
        constexpr std::string_view kCalibrate = "Calibrate, ";
        if (name.rfind(kCalibrate, 0) == 0) name = name.substr(kCalibrate.size());
        names += (names.empty() ? "" : " · ") + name;
        for (const auto& i : pc["inputs"]) {
          const std::string id = i.value("id", "");
          if (!has(fit.inputs, id)) fit.inputs.push_back({id, i.value("required", true)});
        }
        for (const auto& o : pc["outputs"]) {
          const std::string id = o.value("id", "");
          if (!has(fit.outputs, id)) fit.outputs.push_back({id, true});
        }
      }
      // One procedure: its own name ("Set head reference"); several: what they fit, each named.
      fit.name = procs.size() == 1 ? procs[0].value("name", fit.id) : "Calibrate: " + top.name;
      fit.procedures = procs.size() == 1 ? std::string() : names;
      for (const auto& o : fit.outputs) fit.model_state[o.id] = state_of(o.id);
      for (const auto& in : fit.inputs) {
        if (is_model(in.id)) fit.model_state[in.id] = state_of(in.id);
      }
      nodes.push_back(std::move(top));
      nodes.push_back(std::move(fit));
    }
    // The models the band reads that no box makes, in effect all the same (listed with a state): a
    // box each, named by its definition.
    std::set<std::string> made, given;
    for (const auto& n : nodes) {
      for (const auto& o : n.outputs) made.insert(o.id);
    }
    for (std::size_t k = first; k < nodes.size(); ++k) {
      for (const auto& in : nodes[k].inputs) {
        if (is_model(in.id) && !made.count(in.id) && state.count(in.id)) given.insert(in.id);
      }
    }
    for (const auto& id : given) {
      FlowNode g;
      g.id = "model:" + id;
      g.name = output_name(id);
      g.kind = FlowKind::Calibrated;
      g.lane = 1;
      g.outputs.push_back({id, true});
      g.model_state[id] = state[id];
      nodes.push_back(std::move(g));
    }
  }

  /// Whether `from` feeds `to` through `id`. Backward lines (a model, or anything from a step that
  /// runs later, such as an analysis prediction) carry the last value.
  bool feeds(const FlowNode& from, const FlowNode& to, const std::string& id) {
    if (&from == &to) return false;
    bool out = false, in = false;
    for (const auto& o : from.outputs) out = out || o.id == id;
    for (const auto& i : to.inputs) in = in || i.id == id;
    if (!out || !in) return false;
    // A step's input comes from the step it's connected to (PLUGINS-SPEC 18.3): the cameras' box is
    // the step "source", a model's from the fit box of the step that fits it ("<step>#fit").
    if (to.steps) {
      const auto it = to.from.find(id);
      const std::string step = from.kind == FlowKind::Camera ? std::string(oi::kSourceStep) : from.id.substr(0, from.id.find('#'));
      if (it != to.from.end()) return it->second == step;
    }
    return true;
  }
  /// A line that carries the last value rather than this frame's: models, and outputs of steps
  /// that run after the one reading them.
  bool backward(const FlowNode& from, const FlowNode& to, const std::string& id) {
    if (is_model(id)) return true;
    return every_frame(from) && every_frame(to) && from.order >= to.order && from.kind != FlowKind::Camera;
  }
  /// The boxes that run on every frame as tracking goes: the steps, calibrations' included.
  static bool every_frame(const FlowNode& n) { return n.lane == 0 || n.lane == 3; }

  /// The components in use, in the order they run, with the cameras first, placed in columns.
  std::vector<FlowNode> flow_nodes() {
    std::vector<FlowNode> nodes;
    FlowNode cam;
    cam.id = "camera";
    // The source: synthetic eyes, webcam, a recording, videos in place of the cameras…
    cam.name = stats_.playback == oi::kVideoSource ? std::string("Videos") : humanize(source_line());
    cam.kind = FlowKind::Camera;
    // The source's outputs: its contract, from its cameras and what each sees, and the cameras' model.
    const oi::Json source = source_contract();
    for (const auto& o : source["outputs"]) cam.outputs.push_back({o.value("id", ""), true});
    nodes.push_back(cam);
    {
      int frameset = 0, eye = 0;
      for (const auto& s : steps_in_use()) {
        if (s.list == "frameset") nodes.push_back(step_node(s, frameset++));
        if (s.list == "eye" && !s.reads_ahead) nodes.push_back(step_node(s, eye++));
      }
    }
    add_calibration_nodes(nodes);
    {
      // The eye steps that read ahead run after the calibrations (PLUGINS-SPEC 23.3).
      int ahead = 0;
      for (const auto& s : steps_in("eye")) {
        if (s.reads_ahead) nodes.push_back(step_node(s, ahead++));
      }
    }
    {
      int position = 0;
      for (const auto& a : steps_in("analysis")) nodes.push_back(step_node(a, position++));
    }
    add_notes(nodes, source);
    for (auto& n : nodes) {
      if (n.unavailable) n.note = "Not available";
    }

    // Columns: one after the furthest box each reads from. Backward lines (from a step that runs
    // later) don't count; a model from a procedure does, so the procedure sits before the component
    // that uses its model and its line from the bottom lane goes up and to the right. Unless the
    // procedure reads, through the boxes before it, what that component gives (the eye model's procedures
    // read P1 and P4, whose steps read the eye model): then the model's line goes back, as one
    // from a step that runs later, and the boxes don't push each other right without end.
    const std::size_t count = nodes.size();
    std::vector<std::vector<std::size_t>> after(count);       // the boxes each sits after
    std::vector<std::pair<std::size_t, std::size_t>> models;  // a procedure, a box using its model
    for (std::size_t k = 1; k < count; ++k) {
      for (std::size_t j = 0; j < count; ++j) {
        for (const auto& in : nodes[k].inputs) {
          if (!feeds(nodes[j], nodes[k], in.id)) continue;
          if (!backward(nodes[j], nodes[k], in.id)) after[k].push_back(j);
          else if (is_model(in.id) && nodes[j].lane == 1) models.emplace_back(j, k);
        }
      }
    }
    // Whether box `later` sits after box `first`, through the lines counted so far.
    auto sits_after = [&](std::size_t later, std::size_t first) {
      std::vector<char> seen(count, 0);
      std::vector<std::size_t> todo{later};
      while (!todo.empty()) {
        const std::size_t n = todo.back();
        todo.pop_back();
        if (n == first) return true;
        if (seen[n]) continue;
        seen[n] = 1;
        todo.insert(todo.end(), after[n].begin(), after[n].end());
      }
      return false;
    };
    for (const auto& [procedure, box] : models) {
      if (!sits_after(procedure, box)) after[box].push_back(procedure);
    }
    for (std::size_t pass = 0; pass <= count; ++pass) {
      bool changed = false;
      for (std::size_t k = 1; k < count; ++k) {
        int c = std::max(1, nodes[k].column);
        for (const std::size_t j : after[k]) c = std::max(c, nodes[j].column + 1);
        if (c != nodes[k].column) {
          nodes[k].column = c;
          changed = true;
        }
      }
      if (!changed) break;
    }
    return nodes;
  }

  /// What each box runs on, under its title (PLUGINS-SPEC 19.4): the source's cameras and what
  /// they see, how many images an eye step runs on, which eyes a calibration works for.
  void add_notes(std::vector<FlowNode>& nodes, const oi::Json& source) {
    // The cameras: "2 cameras, one per eye", "6 cameras, 3 per eye", "1 camera: both eyes".
    std::vector<std::pair<std::string, int>> sees;  // what, how many cameras, in camera order
    int cameras = 0;
    for (const auto& c : source.value("cameras", oi::Json::array())) {
      ++cameras;
      const std::string what = c.value("sees", "nothing");
      auto it = std::find_if(sees.begin(), sees.end(), [&](const auto& p) { return p.first == what; });
      if (it == sees.end()) sees.push_back({what, 1});
      else ++it->second;
    }
    auto count_of = [&](const char* what) {
      for (const auto& [w, k] : sees) {
        if (w == what) return k;
      }
      return 0;
    };
    std::string cams = std::to_string(cameras) + (cameras == 1 ? " camera" : " cameras");
    const int l = count_of("left eye"), r = count_of("right eye");
    if (cameras == 1 && !sees.empty()) {
      cams += ": " + sees[0].first;
    } else if (l == r && l > 0 && l + r == cameras) {
      cams += l == 1 ? ", one per eye" : ", " + std::to_string(l) + " per eye";
    } else if (cameras > 0) {
      std::string list;
      for (const auto& [w, k] : sees) list += (list.empty() ? "" : ", ") + std::to_string(k) + " " + w;
      cams += ": " + list;
    }
    // The images: one per view, each eye's.
    int views[2] = {0, 0};
    for (const auto& v : source.value("views", oi::Json::array())) {
      const std::string eye = v.value("eye", "");
      if (eye != "both") ++views[eye == "right" ? 1 : 0];  // an image of both eyes has no eye steps
    }
    const int all = views[0] + views[1];
    // How many eye images an eye step runs on each frame: said on its image input.
    std::string images;
    if (all == 0) {
      images = "× 0";
    } else if (views[0] == 0 || views[1] == 0) {
      images = "× " + std::to_string(all) + ", " + (views[0] ? "left" : "right") + " only";
    } else if (views[0] == views[1]) {
      images = "× " + std::to_string(all) + (views[0] == 1 ? std::string() : ", " + std::to_string(views[0]) + " per eye");
    } else {
      images = "× " + std::to_string(all) + ": " + std::to_string(views[0]) + " left, " + std::to_string(views[1]) + " right";
    }
    // A calibration: each eye's (its outputs are per eye) or both together, from each eye's first image.
    auto eyes_of = [&](const FlowNode& n) {
      bool per_eye = false, together = false;
      for (const auto& o : n.outputs) {
        const oi::Json* d = output_definition(o.id);
        const std::string scope = d ? d->value("scope", "") : "";
        per_eye = per_eye || scope == "eye" || scope == "view";
        together = together || scope == "frame";
      }
      std::string s;
      if (per_eye) {
        s = views[0] == 0 && views[1] > 0 ? "right eye" : views[1] == 0 && views[0] > 0 ? "left eye" : "each eye";
        if (together && views[0] > 0 && views[1] > 0) s += ", and both together";
        if (views[0] > 1 || views[1] > 1) s += ", from its first image";
      } else if (together) {
        s = "both eyes together";
      }
      return s;
    };
    for (auto& n : nodes) {
      if (n.kind == FlowKind::Camera) n.note = cams;
      else if (n.kind == FlowKind::Eye && n.lane == 0) n.images = images;
      else if (n.lane == 3) n.note = eyes_of(n);
      if (n.lane == 1 && !n.procedures.empty()) n.note = n.procedures;
      if (n.reads_ahead) n.note = behind_note(n);
    }
  }

  /// How late a step that reads ahead is (PLUGINS-SPEC 23.3): "20 ms behind: reads 20 ms ahead",
  /// and what reprocessing uses when it declared a longer lookahead for it.
  static std::string behind_note(const FlowNode& n) {
    auto ms = [](double x) {
      char b[32];
      std::snprintf(b, sizeof b, "%g ms", x);
      return std::string(b);
    };
    std::string note = ms(n.delay_ms) + " behind: reads " + ms(n.lookahead_ms) + " ahead";
    if (n.delay_ms > n.lookahead_ms + 1e-9) note += ", after steps " + ms(n.delay_ms - n.lookahead_ms) + " behind";
    if (n.reprocessing_ms > n.lookahead_ms) note += "; " + ms(n.reprocessing_ms) + " ahead when reprocessing";
    return note;
  }

  /// Whether something produces `id` for a box that runs at `order` in `lane`: a step before it,
  /// any step for a procedure (it collects what's tracked), any component for a model.
  bool produced_before(const std::vector<FlowNode>& nodes, const std::string& id, int order, int lane = 0) {
    for (const auto& n : nodes) {
      if (!(n.kind == FlowKind::Camera || n.order < order || lane == 1 || is_model(id))) continue;
      for (const auto& o : n.outputs) {
        if (o.id == id) return true;
      }
    }
    return false;
  }

  /// The required inputs nothing before it produces.
  std::vector<std::string> missing_inputs(const std::vector<FlowNode>& nodes, const std::vector<FlowPort>& inputs,
                                                 int order, int lane = 0) {
    std::vector<std::string> missing;
    for (const auto& i : inputs) {
      if (i.required && !produced_before(nodes, i.id, order, lane)) missing.push_back(i.id);
    }
    return missing;
  }

  /// A box's required inputs that nothing feeds: for a step, those not connected (PLUGINS-SPEC
  /// 18.3); what the core or the source hands on, and the others' inputs, by what runs before.
  std::vector<std::string> missing_for(const std::vector<FlowNode>& nodes, const FlowNode& n) {
    std::vector<std::string> missing;
    for (const auto& i : n.inputs) {
      if (!i.required) continue;
      if (n.steps) {
        const auto it = n.from.find(i.id);
        if (it != n.from.end()) {
          if (it->second.empty()) missing.push_back(i.id);
          continue;
        }
      }
      if (!produced_before(nodes, i.id, n.order, n.lane)) missing.push_back(i.id);
    }
    return missing;
  }

  static void dashed_line(ImDrawList* dl, ImVec2 a, ImVec2 b, ImU32 col, float thickness) {
    const float len = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
    const int dashes = std::max(1, static_cast<int>(len / 8));
    for (int i = 0; i < dashes; i += 2) {
      const float t0 = static_cast<float>(i) / dashes, t1 = std::min(1.0f, static_cast<float>(i + 1) / dashes);
      dl->AddLine(ImVec2(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0),
                  ImVec2(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1), col, thickness);
    }
  }
  /// Dashed along a polyline as a whole (8 px on, 8 off), so short segments still dash.
  static void dashed_polyline(ImDrawList* dl, const std::vector<ImVec2>& p, ImU32 col, float thickness) {
    constexpr float kDash = 8.0f;
    float along = 0;  // where in the on-off cycle the next segment starts
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
      const ImVec2 a = p[i], b = p[i + 1];
      const float len = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
      float t = 0;
      while (t < len) {
        const float in_cycle = std::fmod(along, 2 * kDash);
        const float step = std::min(len - t, (in_cycle < kDash ? kDash : 2 * kDash) - in_cycle);
        if (in_cycle < kDash && len > 0) {
          dl->AddLine(ImVec2(a.x + (b.x - a.x) * t / len, a.y + (b.y - a.y) * t / len),
                      ImVec2(a.x + (b.x - a.x) * (t + step) / len, a.y + (b.y - a.y) * (t + step) / len), col, thickness);
        }
        t += step;
        along += step;
      }
    }
  }
  static void dashed_bezier(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 col, float thickness) {
    constexpr int kSteps = 40;
    auto at = [&](float t) {
      const float u = 1 - t;
      return ImVec2(u * u * u * p0.x + 3 * u * u * t * p1.x + 3 * u * t * t * p2.x + t * t * t * p3.x,
                    u * u * u * p0.y + 3 * u * u * t * p1.y + 3 * u * t * t * p2.y + t * t * t * p3.y);
    };
    for (int i = 0; i < kSteps; i += 2) {
      dl->AddLine(at(static_cast<float>(i) / kSteps), at(static_cast<float>(i + 1) / kSteps), col, thickness);
    }
  }
  static void dashed_rect(ImDrawList* dl, ImVec2 p0, ImVec2 p1, ImU32 col) {
    dashed_line(dl, p0, ImVec2(p1.x, p0.y), col, 1.2f);
    dashed_line(dl, ImVec2(p1.x, p0.y), p1, col, 1.2f);
    dashed_line(dl, p1, ImVec2(p0.x, p1.y), col, 1.2f);
    dashed_line(dl, ImVec2(p0.x, p1.y), p0, col, 1.2f);
  }

  /// The diagram: each component a box, a line from each output to whatever reads it. Three bands:
  /// every frame on top, a calibration's every-frame step included (after the eyes); calibration
  /// under it: what fits each calibration's model (its procedures, dashed) and the models the core
  /// gives; after each sample at the bottom: the steps that read ahead, behind the live path, and
  /// the analysis (the PI, 2026-11-19).
  /// Lines that carry the last value (models, predictions) are dashed. Recorded outputs have a
  /// red dot; inputs nothing produces are amber. Clicking a box goes to its card.
  void draw_flow_diagram(std::vector<FlowNode>& nodes) {
    ImFont* small = ui::fonts().small;
    ImFont* body = ui::fonts().body;
    // Fonts are rasterized larger on Retina screens; this is their size on screen.
    const float small_px = small->FontSize * ImGui::GetIO().FontGlobalScale;
    const float body_px = body->FontSize * ImGui::GetIO().FontGlobalScale;
    const float row = small_px + 5;
    const float gap_x = 26, gap_y = 12, pad = 8;
    int columns = 1;
    bool calibration = false;  // a calibration band (lane 1: the fits, the models given)
    bool analysis = false;     // a band of analysis steps (lane 2: their own thread, after each sample)
    for (const auto& n : nodes) {
      columns = std::max(columns, n.column + 1);
      calibration = calibration || n.lane == 1;
      analysis = analysis || n.lane == 2;
    }
    const float avail = ImGui::GetContentRegionAvail().x;
    // One more column at the end for the sinks.
    const int sink_col = columns;
    const int all_cols = columns + 1;
    const float width = std::clamp((avail - gap_x * (all_cols - 1) - 2) / all_cols, 120.0f, 210.0f);
    const float lane_label = calibration || analysis ? small_px + 8 : 0;
    // A step's title, and what it runs on under it.
    auto title = [](const FlowNode& n) { return n.name; };
    auto note_h = [&](const FlowNode& n) {
      return n.note.empty() ? 0.0f : small->CalcTextSizeA(small_px, FLT_MAX, width - 2 * pad, n.note.c_str()).y + 2;
    };
    auto title_h = [&](const FlowNode& n) {
      return body->CalcTextSizeA(body_px, FLT_MAX, width - 2 * pad, title(n).c_str()).y + note_h(n);
    };

    // Sizes and places, band by band: every frame (lanes 0 and 3, a calibration's step after the eyes,
    // above its procedures in a column), calibration (lane 1), after each sample (lane 2).
    auto band_of = [](int lane) { return lane == 0 || lane == 3 ? 0 : lane == 2 ? 2 : 1; };
    float lane_h[3] = {0, 0, 0};  // by band
    for (int band = 0; band < 3; ++band) {
      std::vector<float> column_y(static_cast<std::size_t>(columns), 0.0f);
      for (auto& n : nodes) {
        if (band_of(n.lane) != band) continue;
        const float rows = static_cast<float>(n.inputs.size() + n.outputs.size());
        n.size = ImVec2(width, pad + title_h(n) + 4 + rows * row + pad);
        float& y = column_y[static_cast<std::size_t>(n.column)];
        n.pos = ImVec2(n.column * (width + gap_x), y);
        y += n.size.y + gap_y;
        lane_h[band] = std::max(lane_h[band], y);
      }
    }
    // The sinks: what each takes, among the outputs drawn.
    struct SinkBox {
      const Sink* sink;
      std::vector<std::string> takes;
      ImVec2 pos, size;
    };
    std::vector<SinkBox> sink_boxes;
    {
      float y = 0;
      for (const auto& sk : sinks()) {
        SinkBox b{&sk, {}, {}, {}};
        for (const auto& n : nodes) {
          for (const auto& o : n.outputs) {
            if (sink_takes(sk.id, o.id, n.kind == FlowKind::Camera) && std::find(b.takes.begin(), b.takes.end(), o.id) == b.takes.end()) {
              b.takes.push_back(o.id);
            }
          }
        }
        b.pos = ImVec2(sink_col * (width + gap_x), y);
        // Compact: the dots on the outputs say what goes where; the list is in its card.
        const bool two = std::string(sk.id) == "recording" || std::string(sk.id) == "events";
        b.size = ImVec2(width, pad + body_px + 4 + (two ? 2 : 1) * row + pad);
        y += b.size.y + gap_y;
        lane_h[0] = std::max(lane_h[0], y);
        sink_boxes.push_back(std::move(b));
      }
    }
    // The bands, top to bottom, in the order they run: every frame, calibration, after each sample.
    const float top0 = lane_label;
    const float top1 = top0 + lane_h[0] + 26 + lane_label;
    const float below1 = calibration ? top1 + lane_h[1] : top0 + lane_h[0];
    const float top2 = below1 + 26 + lane_label;
    for (auto& n : nodes) n.pos.y += band_of(n.lane) == 0 ? top0 : band_of(n.lane) == 1 ? top1 : top2;
    for (auto& b : sink_boxes) b.pos.y += lane_label;
    const float height = analysis ? top2 + lane_h[2] : below1;
    const float total_w = all_cols * width + (all_cols - 1) * gap_x;

    ImGui::BeginChild("##flow", ImVec2(0, height + ImGui::GetStyle().ScrollbarSize), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    auto input_at = [&](const FlowNode& n, std::size_t i) {
      return ImVec2(origin.x + n.pos.x, origin.y + n.pos.y + pad + title_h(n) + 4 + (i + 0.5f) * row);
    };
    auto output_at = [&](const FlowNode& n, std::size_t i) {
      return ImVec2(origin.x + n.pos.x + n.size.x,
                    origin.y + n.pos.y + pad + title_h(n) + 4 + (n.inputs.size() + i + 0.5f) * row);
    };

    // Band labels.
    if (calibration || analysis) dl->AddText(small, small_px, origin, col::kTextFaint, "EVERY FRAME");
    if (calibration) {
      const float y = origin.y + top1 - lane_label - 13;
      dashed_line(dl, ImVec2(origin.x, y), ImVec2(origin.x + total_w, y), col::kBorder, 1.0f);
      const ImVec2 at(origin.x, origin.y + top1 - lane_label);
      const char* name = "CALIBRATION";
      dl->AddText(small, small_px, at, col::kCalibration, name);
      const float w = small->CalcTextSizeA(small_px, FLT_MAX, 0, name).x;
      dl->AddText(small, small_px, ImVec2(at.x + w + 8, at.y), col::kTextFaint,
                  "(dashed: what fits each calibration's model, run from the Calibrate tab; its every-frame step, "
                  "gaze from the measures with the model, is in the row above)");
    }
    if (analysis) {
      const float y = origin.y + top2 - lane_label - 13;
      dashed_line(dl, ImVec2(origin.x, y), ImVec2(origin.x + total_w, y), col::kBorder, 1.0f);
      // Steps that read ahead are in it too (PLUGINS-SPEC 23.3): as far behind as they read ahead.
      const bool ahead = std::any_of(nodes.begin(), nodes.end(), [](const FlowNode& n) { return n.reads_ahead; });
      dl->AddText(small, small_px, ImVec2(origin.x, origin.y + top2 - lane_label), col::kTextFaint,
                  ahead ? "AFTER EACH SAMPLE  (their own threads: they never delay tracking. A step that reads ahead runs "
                          "that far behind, and its outputs, marked +ms, come that much later)"
                        : "AFTER EACH SAMPLE  (their own thread: they never delay tracking)");
    }


    // Which box the mouse is over, to light up its lines.
    int hovered = -1;
    for (std::size_t k = 0; k < nodes.size(); ++k) {
      ImGui::SetCursorScreenPos(ImVec2(origin.x + nodes[k].pos.x, origin.y + nodes[k].pos.y));
      ImGui::PushID(static_cast<int>(k));
      if (ImGui::InvisibleButton("##node", nodes[k].size)) {
        // Select it: its card shows in the column at the side (a procedure: its component's card).
        const std::string id = nodes[k].id.substr(0, nodes[k].id.find('#'));
        selected_step_ = selected_step_ == id ? std::string() : id;
      }
      if (ImGui::IsItemHovered()) {
        hovered = static_cast<int>(k);
        const FlowNode& n = nodes[k];
        if (n.lane == 3) {
          ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
          ui::tooltip("%s\nRuns every frame, after the eyes: the measures to calibrated data, with the model in "
                      "effect.\nClick: its settings, at the side.",
                      n.id.c_str());
        } else if (n.lane == 1) {
          ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
          ui::tooltip("%s\nFits the model: runs from the Calibrate tab, while tracking, and only then.\nClick: its "
                      "settings, at the side.",
                      n.id.substr(0, n.id.find('#')).c_str());
        } else {
          ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
          ui::tooltip("%s\nClick: its settings, at the side.", n.kind == FlowKind::Camera ? "camera" : n.id.c_str());
        }
      }
      ImGui::PopID();
    }

    // Lines, under the boxes.
    for (std::size_t k = 1; k < nodes.size(); ++k) {
      const FlowNode& to = nodes[k];
      for (std::size_t i = 0; i < to.inputs.size(); ++i) {
        for (std::size_t j = 0; j < nodes.size(); ++j) {
          const FlowNode& from = nodes[j];
          const std::string& id = to.inputs[i].id;
          if (!feeds(from, to, id)) continue;
          if (every_frame(to) && every_frame(from) && !backward(from, to, id) && from.order >= to.order &&
              from.kind != FlowKind::Camera) {
            continue;
          }
          const bool lit = hovered == static_cast<int>(k) || hovered == static_cast<int>(j);
          const ImU32 c = lit ? col::kAccent : is_model(id) ? col::alpha(col::kModel, 150) : col::rgb(0x8B94A3, 110);
          const float th = lit ? 2.0f : 1.3f;
          const bool back = backward(from, to, id);
          std::size_t o = 0;
          while (o < from.outputs.size() && from.outputs[o].id != id) ++o;
          const ImVec2 a = output_at(from, o), b = input_at(to, i);
          if (b.x > a.x + 4) {
            const float dx = std::max(20.0f, (b.x - a.x) * 0.5f);
            if (back) dashed_bezier(dl, a, ImVec2(a.x + dx, a.y), ImVec2(b.x - dx, b.y), b, c, th);
            else dl->AddBezierCubic(a, ImVec2(a.x + dx, a.y), ImVec2(b.x - dx, b.y), b, c, th);
          } else {
            // Going back to the left: out to the right, under the lane, and in from the left.
            const float under = origin.y + (band_of(to.lane) == 1 ? top1 + lane_h[1] : lane_label + lane_h[0]) + 6;
            const ImVec2 a1(a.x + 14, a.y), b1(b.x - 14, b.y);
            dashed_bezier(dl, a, ImVec2(a.x + 30, a.y), ImVec2(a1.x + 10, under), ImVec2(a1.x - 20, under), c, th);
            dashed_line(dl, ImVec2(a1.x - 20, under), ImVec2(b1.x + 20, under), c, th);
            dashed_bezier(dl, ImVec2(b1.x + 20, under), ImVec2(b1.x - 10, under), ImVec2(b.x - 30, b.y), b, c, th);
          }
        }
      }
    }

    // Boxes.
    for (std::size_t k = 0; k < nodes.size(); ++k) {
      const FlowNode& n = nodes[k];
      const ImVec2 p0(origin.x + n.pos.x, origin.y + n.pos.y), p1(p0.x + n.size.x, p0.y + n.size.y);
      const auto missing = missing_for(nodes, n);
      const bool hot = hovered == static_cast<int>(k);
      const bool selected = !selected_step_.empty() && n.id.substr(0, n.id.find('#')) == selected_step_;
      const bool calibrating = n.lane == 1 || n.lane == 3;  // calibration's color
      dl->AddRectFilled(p0, p1, selected ? col::kFieldActive : n.lane == 1 ? col::kCard : col::kField, 6);
      const ImU32 border = hot || selected      ? col::kAccent
                           : n.unavailable      ? col::kBad
                           : !missing.empty()   ? col::kWarn
                           : calibrating        ? col::alpha(col::kCalibration, n.lane == 1 ? 150 : 120)
                                                : col::kBorder;
      if (n.lane == 1) dashed_rect(dl, p0, p1, border);
      else dl->AddRect(p0, p1, border, 6, 0, selected ? 2.5f : hot || !missing.empty() || n.unavailable ? 1.5f : 1.0f);
      if (n.lane == 3) dl->AddRectFilled(p0, ImVec2(p0.x + 4, p1.y), col::kCalibration, 6, ImDrawFlags_RoundCornersLeft);
      const std::string shown_title = title(n);
      dl->AddText(body, body_px, ImVec2(p0.x + pad, p0.y + pad), col::kText,
                  shown_title.c_str(), nullptr, width - 2 * pad);
      if (!n.note.empty()) {
        const float y = p0.y + pad + title_h(n) - note_h(n) + 1;
        dl->AddText(small, small_px, ImVec2(p0.x + pad, y),
                    n.unavailable ? col::kBad : n.lane == 3 ? col::kCalibration : col::kTextDim, n.note.c_str(), nullptr,
                    width - 2 * pad);
      }
      dl->PushClipRect(p0, p1, true);
      for (std::size_t i = 0; i < n.inputs.size(); ++i) {
        const ImVec2 at = input_at(n, i);
        const std::string& id = n.inputs[i].id;
        const bool lacking = !produced_before(nodes, id, n.order, n.lane);
        std::string label = output_name(id);
        if (id == oi::out::ImageEye::kId && !n.images.empty()) label += " " + n.images;  // how many, each frame
        ImU32 c = lacking && n.inputs[i].required ? col::kWarn : lacking ? col::kTextFaint : is_model(id) ? col::kModel : col::kTextDim;
        if (lacking) {
          label += n.inputs[i].required ? " (missing)" : " (optional)";
        } else if (auto s = n.model_state.find(id); s != n.model_state.end()) {
          label += " · " + s->second;
          if (n.inputs[i].required && s->second.rfind("none", 0) == 0) c = col::kWarn;  // optional: no warning
        }
        dl->AddText(small, small_px, ImVec2(at.x + 9, at.y - small_px * 0.5f), c, label.c_str());
      }
      for (std::size_t o = 0; o < n.outputs.size(); ++o) {
        const ImVec2 at = output_at(n, o);
        const std::string& id = n.outputs[o].id;
        bool used = false;
        for (std::size_t j = 0; j < nodes.size() && !used; ++j) {
          if (j != k) used = feeds(n, nodes[j], id);
        }
        std::string label = output_name(id);
        // Late outputs say how late: a step that reads ahead adds them that long after the sample.
        if (n.reads_ahead) {
          char late[32];
          std::snprintf(late, sizeof late, " · +%g ms", n.delay_ms);
          label += late;
        }
        ImU32 label_col = !used ? col::kTextFaint : is_model(id) ? col::kModel : col::kTextDim;
        if (auto st = n.model_state.find(id); st != n.model_state.end()) {
          // A model its procedures make: where it stands.
          label += " · " + st->second;
          label_col = st->second.rfind("none", 0) == 0 ? col::kWarn : col::kModel;
        }
        const float w = small->CalcTextSizeA(small_px, FLT_MAX, 0, label.c_str()).x;
        // A dot for each sink that takes it, in the sink's color. Recording's can be clicked: a
        // filled dot is recorded, a ring could be and isn't.
        float dx = at.x - 9 - w - 7;
        for (auto it = sinks().rbegin(); it != sinks().rend(); ++it) {
          const bool rec = std::string(it->id) == "recording";
          const bool takes = sink_takes(it->id, id, n.kind == FlowKind::Camera);
          const bool can = rec && recordable(id);
          if (!takes && !can) continue;
          used = used || takes;
          const ImVec2 c(dx, at.y);
          if (takes) dl->AddCircleFilled(c, 3, it->color);
          else dl->AddCircle(c, 3, it->color, 0, 1.2f);
          if (can) {
            const ImVec2 m = ImGui::GetMousePos();
            if (std::abs(m.x - c.x) < 6 && std::abs(m.y - c.y) < 6 && ImGui::IsWindowHovered()) {
              ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
              ui::tooltip("%s: %s recordings.\nClick to %s it (from the next recording).", output_name(id).c_str(),
                          takes ? "kept in" : "left out of", takes ? "leave out" : "keep");
              if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) set_recorded(id, !takes);
            }
          }
          dx -= 8;
        }
        dl->AddText(small, small_px, ImVec2(at.x - 9 - w, at.y - small_px * 0.5f), label_col, label.c_str());
        if (is_model(id) && ImGui::IsWindowHovered()) {
          // Not in every sample: what it is, as its definition says, and how a recording keeps it.
          const ImVec2 m = ImGui::GetMousePos();
          if (m.x >= at.x - 9 - w && m.x <= at.x && std::abs(m.y - at.y) < small_px * 0.6f) {
            const oi::Json* d = output_definition(id);
            ui::tooltip("%s\n\nNot in every sample: a recording keeps it when it changes.",
                        d != nullptr ? d->value("user", "").c_str() : output_name(id).c_str());
          }
        }
      }
      dl->PopClipRect();
      // Ports on the edges.
      for (std::size_t i = 0; i < n.inputs.size(); ++i) {
        const bool lacking = n.inputs[i].required &&
                             !produced_before(nodes, n.inputs[i].id, n.order, n.lane);
        dl->AddCircleFilled(input_at(n, i), 3.5f, lacking ? col::kWarn : is_model(n.inputs[i].id) ? col::kModel : col::kTextDim);
      }
      for (std::size_t o = 0; o < n.outputs.size(); ++o) {
        dl->AddCircleFilled(output_at(n, o), 3.5f, is_model(n.outputs[o].id) ? col::kModel : col::kTextDim);
      }
    }
    // Sinks: what each takes, listed; no lines (one per output would be too many).
    for (const auto& b : sink_boxes) {
      const ImVec2 p0(origin.x + b.pos.x, origin.y + b.pos.y), p1(p0.x + b.size.x, p0.y + b.size.y);
      const std::string sid = std::string("sink:") + b.sink->id;
      ImGui::SetCursorScreenPos(p0);
      ImGui::PushID(sid.c_str());
      if (ImGui::InvisibleButton("##sink", b.size)) selected_step_ = selected_step_ == sid ? std::string() : sid;
      const bool hot = ImGui::IsItemHovered();
      if (hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::tooltip("%s\nClick: what it takes, and its settings, at the side.", b.sink->help);
      }
      ImGui::PopID();
      const bool selected = selected_step_ == sid;
      dl->AddRectFilled(p0, p1, selected ? col::kFieldActive : col::kCard, 6);
      dl->AddRect(p0, p1, hot || selected ? col::kAccent : col::kBorder, 6, 0, selected ? 2.5f : 1.0f);
      dl->AddRectFilled(p0, ImVec2(p0.x + 4, p1.y), b.sink->color, 6, ImDrawFlags_RoundCornersLeft);
      dl->AddCircleFilled(ImVec2(p0.x + pad + 5, p0.y + pad + body_px * 0.5f), 4, b.sink->color);
      dl->AddText(body, body_px, ImVec2(p0.x + pad + 14, p0.y + pad), col::kText, b.sink->name);
      dl->PushClipRect(p0, p1, true);
      int measures = 0, events = 0;
      for (const auto& id : b.takes) (id.rfind("event/", 0) == 0 ? events : measures) += 1;
      char what[64];
      std::string what2;  // a second line, in the boxes that have one
      const std::string sid_name = b.sink->id;
      auto plural = [](int n) { return n == 1 ? "" : "s"; };
      if (sid_name == "recording") {
        // The columns the samples file will have: timing, and those of the outputs kept.
        const int columns = static_cast<int>(record_column_count());
        std::snprintf(what, sizeof what, "%d output%s", measures, plural(measures));
        what2 = std::to_string(columns) + " columns";
      } else if (sid_name == "events") {
        std::snprintf(what, sizeof what, "%d event type%s", events, plural(events));
        what2 = "and the log";
      } else if (sid_name == "video") {
        const int cams = static_cast<int>(cameras().size());
        std::snprintf(what, sizeof what, "%s", b.takes.empty() ? "off" : (std::to_string(cams) + (cams == 1 ? " camera" : " cameras")).c_str());
      } else {
        std::snprintf(what, sizeof what, "%d output%s, %d event%s", measures, plural(measures), events, plural(events));
      }
      const bool none = b.takes.empty() && sid_name != "events";
      dl->AddText(small, small_px, ImVec2(p0.x + pad + 14, p0.y + pad + body_px + 6), none ? col::kTextFaint : col::kTextDim,
                  none ? "nothing" : what);
      if (!what2.empty()) {
        dl->AddText(small, small_px, ImVec2(p0.x + pad + 14, p0.y + pad + body_px + 6 + row), col::kTextDim, what2.c_str());
      }
      dl->PopClipRect();
    }
    ImGui::SetCursorScreenPos(origin);
    // A click on the background, on no box: nothing selected.
    if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered()) {
      selected_step_.clear();
    }
    ImGui::Dummy(ImVec2(total_w, height));
    ImGui::EndChild();

    // Legend.
    ImDrawList* wl = ImGui::GetWindowDrawList();
    auto key = [&](ImU32 dot, const char* text) {
      const ImVec2 p = ImGui::GetCursorScreenPos();
      wl->AddCircleFilled(ImVec2(p.x + 4, p.y + ImGui::GetTextLineHeight() * 0.5f), 3.5f, dot);
      ImGui::Dummy(ImVec2(10, 0));
      ImGui::SameLine(0, 4);
      ui::caption("%s", text);
      ImGui::SameLine(0, 16);
    };
    ImGui::PushFont(small);
    for (const auto& sk : sinks()) key(sk.color, sk.name);
    key(col::kWarn, "missing: nothing produces it");
    ImGui::TextColored(col::vec(col::kTextFaint), "dim: not used    dashed: the last value (models, predictions)");
    ImGui::PopFont();
  }

  /// The Data pipeline view (UI-SPEC 4): the data flow on the left; at the side, the card of the box
  /// selected (what it does, the component doing it, its settings), or Add a step. The diagram never
  /// moves when a box is clicked.
  /// The width of a Profile view's drawing, the same in the Data pipeline, the Rig and the Eye model
  /// (the PI, 2026-11-24): the settings column beside it is a third of the width, 300 to 430 px.
  /// Draggable: the divider between them (profile_splitter) sets the settings column's width, the same in the three views.
  float profile_drawing_width(const ImVec2& avail) const {
    const float right = profile_right_w_ > 0 ? std::clamp(profile_right_w_, 240.0f, std::max(240.0f, avail.x - 300.0f))
                                             : std::clamp(avail.x * 0.34f, 300.0f, 430.0f);
    return avail.x - right - 14.0f;
  }

  /// The divider between a Profile view's drawing and its settings column (after the drawing's child, in its place): a thin line,
  /// a resize cursor over it, dragged to make the settings column wider or narrower.
  void profile_splitter(const ImVec2& avail, float left_w) {
    ImGui::SameLine(0, 0);
    ImGui::InvisibleButton("##profilesplit", ImVec2(14.0f, avail.y));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    if (ImGui::IsItemActive()) {
      const float base = profile_right_w_ > 0 ? profile_right_w_ : avail.x - left_w - 14.0f;
      profile_right_w_ = std::clamp(base - ImGui::GetIO().MouseDelta.x, 240.0f, std::max(240.0f, avail.x - 300.0f));
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) profile_right_w_ = 0;  // back to the default
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const float x = std::floor((a.x + b.x) * 0.5f);
    ImGui::GetWindowDrawList()->AddLine(ImVec2(x, a.y + 4), ImVec2(x, b.y - 4), hot ? col::kAccent : col::kBorder, hot ? 2.0f : 1.0f);
    ImGui::SameLine(0, 0);
  }

  void draw_tracking_steps(bool can_change, bool can_edit_steps) {
    std::vector<FlowNode> nodes = flow_nodes();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    ImGui::BeginChild("##diagram", ImVec2(profile_drawing_width(avail), 0));
    corner_help(ImGui::GetCursorScreenPos(), ImGui::GetContentRegionAvail().x,
                "The data flows from the source, on the left, through the steps in the order they run: the tracking steps on every frame, a "
                "band of calibration (the fits, the models given), a band of analysis steps (after each sample, on their own thread), and "
                "the sinks last. The Add buttons add a step of each kind. Click a box for its settings; with none clicked, every step's are "
                "shown beside the diagram.");
    if (!idle()) {
      // What can change now (UI-SPEC 4): settings apply live; the steps and the source don't.
      ImGui::PushTextWrapPos(0);
      ui::dot_text(col::kAccent, "%s", stats_.recording ? "Recording: steps change when stopped."
                                                       : "Tracking: steps change when stopped.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
    }
    // At the top, where they are found (the PI, 2026-11-24).
    // One add button per kind, in the order the data goes (the PI, UI-SPEC 13.4): each opens Add at
    // its kind.
    if (selected_step_.rfind("#add:", 0) == 0) {  // --step #add:<kind>, for screenshots
      const std::string k = selected_step_.substr(5);
      add_kind_ = k == "calibration" ? 2 : k == "analysis" ? 3 : k == "sink" ? 4 : 1;
      selected_step_ = "#add";
    }
    static const char* const kAdd[] = {"", "Tracking step", "Calibration", "Analysis step", "Sink"};  // no source: it is not added or changed here
    for (int k = 1; k < 5; ++k) {
      if (k > 1) ImGui::SameLine(0, 6);
      ImGui::PushID(k);
      const bool on = selected_step_ == "#add" && add_kind_ == k;
      if (ui::icon_button("add", Icon::Plus, kAdd[k], on ? Tone::Primary : Tone::Neutral)) {
        selected_step_ = on ? std::string() : "#add";
        add_kind_ = k;
        add_open_.clear();
      }
      ImGui::PopID();
    }
    ImGui::Spacing();
    draw_flow_diagram(nodes);
    ImGui::EndChild();
    profile_splitter(avail, profile_drawing_width(avail));
    ImGui::BeginChild("##side", ImVec2(0, 0));
    bool drew = false;
    auto want = [&](const std::string& id) {
      const bool w = id == selected_step_;
      drew = drew || w;
      return w;
    };

    // The steps in use, in the order they run, and which card shows each shared setting: the
    // last step that declares it (the pupil threshold, with the refined pupil).
    const std::vector<StepView> steps = steps_in_use();
    std::map<std::string, std::string> owners;
    for (const auto& st : steps) {
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("settings")) continue;
      for (const auto& set : (*e)["settings"]) {
        const std::string path = step_path(st, set.value("path", ""));
        if (path.rfind(step_prefix(st), 0) != 0) owners[path] = st.id;
      }
    }
    auto card = [&](const StepView& st) {
      if (!want(st.id)) return;
      draw_step_card(st, steps, nodes, owners, can_edit_steps);
    };

    // The source: which one, its own settings, what each camera sees and the camera controls.
    if (want("camera")) {
      ImGui::BeginDisabled(!can_change);
      draw_source_card();
      ImGui::EndDisabled();
      ImGui::Spacing();
      // In a card of its own, with the card's padding: the rows line up with the text above (they were drawn bare, further left).
      ui::begin_card("sourcesettings");
      draw_source_settings();
      ui::end_card();
    }

    // Whole-frame steps first (a webcam's face tracking), then the eye steps.
    for (const auto& st : steps) {
      if ((st.list == "frameset" || st.list == "eye") && !st.reads_ahead) card(st);
    }
    // Calibrations (their every-frame part gives calibrated data; their procedures run in the
    // Calibrate tab), then the eye steps that read ahead (after the calibrations, behind the live
    // path), then the steps on the samples (analysis steps): the order they run in.
    for (const auto& st : steps) {
      if (st.list == "calibration" || st.list == "analysis" || st.reads_ahead) card(st);
    }
    // A sink: what it takes, and its settings.
    for (const auto& sk : sinks()) {
      if (!want(std::string("sink:") + sk.id)) continue;
      ui::begin_card("sink");
      ImGui::PushFont(ui::fonts().title);
      ui::dot_text(sk.color, "%s", sk.name);
      ImGui::PopFont();
      ImGui::PushTextWrapPos(0);
      ui::caption("%s", sk.help);
      std::string takes;
      for (const auto& n : nodes) {
        for (const auto& o : n.outputs) {
          const std::string name = output_name(o.id);
          if (sink_takes(sk.id, o.id, n.kind == FlowKind::Camera) && takes.find(name) == std::string::npos) takes += (takes.empty() ? "" : ", ") + name;
        }
      }
      if (std::string(sk.id) != "recording") ui::caption("Takes: %s.", takes.empty() ? "nothing yet" : takes.c_str());
      if (std::string(sk.id) == "recording") {
        ImGui::PopTextWrapPos();
        // What it keeps: one switch per output it can keep (also the red dots in the diagram).
        ui::group_header("Keeps", true);
        std::vector<std::string> seen;
        for (const auto& n : nodes) {
          for (const auto& o : n.outputs) {
            if (!recordable(o.id) || std::find(seen.begin(), seen.end(), o.id) != seen.end()) continue;
            seen.push_back(o.id);
            bool on = recorded(o.id);
            ImGui::PushID(o.id.c_str());
            if (ImGui::Checkbox(output_name(o.id).c_str(), &on)) set_recorded(o.id, on);
            if (ImGui::IsItemHovered()) ui::tooltip("%s, from %s", o.id.c_str(), n.name.c_str());
            ImGui::PopID();
          }
        }
        if (seen.empty()) ui::caption("Nothing in this pipeline yet.");
        ImGui::PushTextWrapPos(0);
        ui::caption("Always kept: frame timing, the models and the program's log (<session>_log.jsonl). Changes apply from "
                    "the next recording and are saved with the profile.%s",
                    stats_.recording ? " A recording is running: it keeps what it started with." : "");
      } else if (std::string(sk.id) == "events") {
        ui::caption("File: <session>_events.tsv, what the pipeline found (saccades, blinks…), one line each: host time, frame number, source, type, message. The record list says which types; marks, settings edits and calibration are in the log instead.");
      } else if (std::string(sk.id) == "video") {
        ui::caption("Off, a session can't be tracked again offline; on, it takes the most disk space.");
      } else if (std::string(sk.id) == "monitor") {
        ui::caption("Add, remove and order its panels in the Monitor tab (+ Add panel).");
      } else {
        ui::caption("Network and shared-memory settings: System · Remote control. The Lab Streaming Layer bridge "
                    "(openiris2-lsl) is one of these clients.");
      }
      ImGui::PopTextWrapPos();
      ui::end_card();
      if (std::string(sk.id) == "recording" || std::string(sk.id) == "video") {
        // Its own settings: the camera videos' switch and compression, or the rest of recording's.
        const bool video = std::string(sk.id) == "video";
        const auto descs = client_->settings()->descriptors();
        const auto snap = client_->settings()->snapshot();
        ImGui::Spacing();
        if (ImGui::BeginTable("##sinksettings", 2, ImGuiTableFlags_SizingStretchProp)) {
          ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.45f);
          ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.55f);
          for (int i = 0; i < static_cast<int>(descs.size()); ++i) {
            const auto& d = descs[static_cast<std::size_t>(i)];
            if (d.path.rfind("recording.", 0) != 0) continue;
            const bool video_setting = d.path == "recording.raw_video" || d.path == "recording.video_format" ||
                                       d.path == "recording.compression_level";
            if (video != video_setting) continue;
            draw_setting_row(d, snap->value(i), humanize(d.path.substr(10)));
          }
          ImGui::EndTable();
        }
        if (!video) draw_recordings_folder();
      }
    }
    if (selected_step_ == "#add") {
      draw_add_step(nodes, can_edit_steps);
      drew = true;
    }
    if (!drew) {
      // Nothing selected (or what was selected was removed): every step's settings, in the order the
      // steps run (the PI, 2026-11-24); a click on a box shows that one's alone.
      selected_step_.clear();
      bool any = false;
      // In three blocks, by what the steps do (the PI, 2026-11-24): tracking, calibrating, analysing.
      // Compact inside: a label for each step, its rows close together.
      struct Block {
        const char* title;
        std::vector<const StepView*> steps;
      };
      std::vector<Block> blocks = {{"Tracking", {}}, {"Calibration", {}}, {"Analysis", {}}};
      for (const auto& st : steps) {
        if (st.list == "source") continue;  // the source's settings are in its own card and in the Rig, not among the steps'
        const oi::Json* e = catalog_entry(st.component);
        if (st.missing || !e || !e->contains("settings") || (*e)["settings"].empty()) continue;
        blocks[st.list == "calibration" ? 1 : st.list == "analysis" ? 2 : 0].steps.push_back(&st);
      }
      ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 3));
      ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(ImGui::GetStyle().CellPadding.x, 1));
      for (const auto& blk : blocks) {
        if (blk.steps.empty()) continue;
        any = true;
        ui::begin_card(blk.title);
        ui::card_title(blk.title);
        bool first = true;
        for (const StepView* st : blk.steps) {
          ImGui::PushID(st->id.c_str());
          const oi::Json* e = catalog_entry(st->component);
          ui::group_header(e->value("name", st->component).c_str(), first);
          first = false;
          draw_step_settings(e, *st, owners);
          ImGui::PopID();
        }
        ui::end_card();
        ImGui::Spacing();
      }
      ImGui::PopStyleVar(2);
      if (!any) {
        ui::begin_card("hint");
        ImGui::PushTextWrapPos(0);
        ui::card_title(steps.empty() ? "No steps yet" : "No settings");
        ui::caption("%s", steps.empty() ? "The pipeline is empty: add a step with the buttons above the diagram."
                                        : "None of the steps has settings. Click a box to see what it does.");
        ImGui::PopTextWrapPos();
        ui::end_card();
      }
    }
    ImGui::EndChild();
  }

  /// "Add Face (MediaPipe) first.": the components that could run before `order` and produce `id`.
  std::string producer_hint(const std::string& id, int order) {
    std::string names;
    for (const auto& c : add_candidates()) {
      if (c.order > next_list_base(order)) continue;
      for (const auto& o : c.outputs) {
        if (o.id == id) names += (names.empty() ? "" : " or ") + c.name;
      }
    }
    return names.empty() ? "" : " Add " + names + " first.";
  }

  /// "Needs X": and what could be added to produce it.
  void draw_missing_input(const std::string& id, int order, bool /*can_change*/) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col::vec(col::kWarn), "Needs %s, which no step produces.%s", output_name(id).c_str(),
                       producer_hint(id, order).c_str());
    ImGui::PopTextWrapPos();
  }

  /// Every component that could be added (PLUGINS-SPEC 18.5): the stages, calibrations and analysis
  /// components not in use. Each is placed by what it reads, so it may read any step of its own list
  /// or one before: its order is the start of the next list.
  std::vector<FlowNode> add_candidates(bool with_used = false) {
    std::set<std::string> used;
    if (!with_used) {
      for (const auto& s : steps_in_use()) used.insert(s.component);
    }
    std::vector<FlowNode> out;
    for (const auto& st : stages_for("frameset")) {
      if (!used.count(st.name)) out.push_back(flow_node(st.name, FlowKind::FrameSet, list_base("eye")));
    }
    for (const auto& st : stages_for("eye")) {
      if (!used.count(st.name)) out.push_back(flow_node(st.name, FlowKind::Eye, list_base("calibration")));
    }
    for (const auto& c : components_of_kind("calibration")) {
      if (used.count(c.name)) continue;
      FlowNode n = flow_node(c.name, FlowKind::Calibrated, list_base("analysis"));
      // Its own procedures make its models: they aren't something to add first.
      std::vector<FlowPort> inputs;
      for (const auto& i : n.inputs) {
        if (!is_model(i.id)) inputs.push_back(i);
      }
      n.inputs = inputs;
      out.push_back(std::move(n));
    }
    for (const auto& a : components_of_kind("analysis")) {
      if (!used.count(a.name)) out.push_back(flow_node(a.name, FlowKind::Analysis, 1000));
    }
    return out;
  }

  /// Adding to the pipeline (UI-SPEC 13.4): one kind at a time (sources, tracking steps,
  /// calibrations, analysis steps, sinks), a search across them, and one line per component: its name,
  /// its short line, Add. A row opens to its whole description; what can't be added yet says what it
  /// needs; components in use are folded at the end of their kind.
  void draw_add_step(const std::vector<FlowNode>& nodes, bool can_change) {
    const std::vector<FlowNode> all = add_candidates(true);
    std::set<std::string> used;
    for (const auto& s : steps_in_use()) used.insert(s.component);
    ui::begin_card("addstep");
    ui::card_title("Add");
    static const char* const kKinds[] = {"", "Tracking", "Calibration", "Analysis", "Sinks"};  // 0, the source, is not added here
    int kind = add_kind_ - 1;
    if (ui::segmented("##addkind", kKinds + 1, 4, &kind)) {
      add_kind_ = kind + 1;
      add_open_.clear();
    }
    ImGui::Spacing();
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##addsearch", "Search: a name, what it does, what it gives\xE2\x80\xA6", add_filter_,
                             sizeof add_filter_);
    std::vector<std::string> words;
    {
      std::istringstream in(add_filter_);
      for (std::string w; in >> w;) {
        for (char& c : w) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        words.push_back(w);
      }
    }
    const bool searching = !words.empty();
    ImGui::Spacing();
    if (!searching && add_kind_ == 4) {
      ImGui::PushTextWrapPos(0);
      ui::caption("Always there: Samples file, Events file, Camera videos, Monitor and Remote clients. Click one in the "
                  "diagram for what it takes.");
      ui::caption("Adding others (a Lab Streaming Layer outlet in the app) comes later.");
      ImGui::PopTextWrapPos();
      ui::end_card();
      return;
    }
    auto kind_of = [](const FlowNode& c) {
      return c.kind == FlowKind::Calibrated ? 2 : c.kind == FlowKind::Analysis ? 3 : 1;
    };
    auto matches = [&](const FlowNode& c) {
      if (!searching) return kind_of(c) == add_kind_;
      const oi::Json* e = catalog_entry(c.id);
      std::string hay = c.name + " " + c.id + " " + kKinds[kind_of(c)];
      if (e) hay += " " + e->value("summary", std::string()) + " " + e->value("user", std::string());
      for (const auto& port : c.inputs) hay += " " + output_name(port.id);
      for (const auto& port : c.outputs) hay += " " + output_name(port.id);
      for (char& ch : hay) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      for (const auto& w : words) {
        if (hay.find(w) == std::string::npos) return false;
      }
      return true;
    };
    auto add = [&](const FlowNode& c) {
      try {
        const oi::Json r = client_->call("pipeline.add", {{"component", c.component}});
        if (r.contains("step")) selected_step_ = r.at("step").get<std::string>();
      } catch (const std::exception& e) {
        notify(e.what(), true);
      }
    };
    // One line: its name and short line (or what it needs), and Add. Open: the whole description.
    auto row = [&](const FlowNode& c, const std::vector<std::string>& missing, bool again) {
      ImGui::PushID(c.id.c_str());
      const oi::Json* e = catalog_entry(c.id);
      const std::string summary = e ? e->value("summary", std::string()) : std::string();
      const std::string user = e ? e->value("user", std::string()) : std::string();
      const bool open = add_open_ == c.id;
      const float add_w = 96;
      const float x0 = ImGui::GetCursorPosX();
      const float w = std::max(80.0f, ImGui::GetContentRegionAvail().x - add_w - 8);
      if (ImGui::Selectable("##row", open, ImGuiSelectableFlags_AllowOverlap, ImVec2(w, ImGui::GetFrameHeight()))) {
        add_open_ = open ? std::string() : c.id;
      }
      if (ImGui::IsItemHovered() && !open && !user.empty()) ui::tooltip("%s", user.c_str());
      ImGui::SameLine(x0 + 6);
      ImGui::AlignTextToFramePadding();
      const ImU32 name_col = missing.empty() ? col::kText : col::kTextDim;
      ImGui::TextColored(col::vec(name_col), "%s", c.name.c_str());
      ImGui::SameLine(0, 10);
      const float room = x0 + w - ImGui::GetCursorPosX() - 6;
      ImGui::PushFont(ui::fonts().small);
      ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (ImGui::GetFrameHeight() - ImGui::GetTextLineHeight()) * 0.5f - 1);
      if (missing.empty()) {
        ImGui::TextColored(col::vec(col::kTextDim), "%s", fit_text(summary, room).c_str());
      } else {
        ImGui::TextColored(col::vec(col::kWarn), "%s", fit_text("Needs " + output_name(missing.front()) + " first", room).c_str());
      }
      ImGui::PopFont();
      ImGui::SameLine(x0 + w + 8);
      const bool once = c.kind == FlowKind::Calibrated || c.kind == FlowKind::Analysis;
      if (again && once) {
        ImGui::AlignTextToFramePadding();
        ui::caption("In use");
      } else {
        ImGui::BeginDisabled(!can_change || !missing.empty());
        if (ui::icon_button("add", Icon::Plus, again ? "Another" : "Add", missing.empty() && !again ? Tone::Primary : Tone::Neutral,
                            true, 0, add_w - 8)) {
          add(c);
        }
        ImGui::EndDisabled();
        if (again && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
          ui::tooltip("A second step of this component, with its own settings (for example to compare two settings).");
        }
      }
      if (open) {
        ImGui::Indent(12);
        ImGui::PushTextWrapPos(0);
        if (searching) ui::caption("%s", kKinds[kind_of(c)]);
        ImGui::TextColored(col::vec(col::kTextDim), "%s", user.c_str());
        ImGui::PopTextWrapPos();
        for (const auto& m : missing) draw_missing_input(m, c.order, can_change);
        ImGui::Unindent(12);
        ImGui::Spacing();
      }
      ImGui::PopID();
    };
    // Groups as the diagram's bands: the whole frame and the eye image (tracking), calibration,
    // after each sample (analysis).
    struct Group {
      const char* title;
      std::function<bool(const FlowNode&)> in;
    };
    const Group groups[] = {{"Whole frame", [](const FlowNode& c) { return c.kind == FlowKind::FrameSet; }},
                            {"Eye image", [](const FlowNode& c) { return c.kind == FlowKind::Eye; }},
                            {"Calibration", [](const FlowNode& c) { return c.kind == FlowKind::Calibrated; }},
                            {"After each sample", [](const FlowNode& c) { return c.kind == FlowKind::Analysis; }}};
    int shown = 0;
    bool first = true;
    for (const auto& g : groups) {
      std::vector<const FlowNode*> ready, blocked, in_use;
      for (const auto& c : all) {
        if (!g.in(c) || !matches(c)) continue;
        if (used.count(c.component)) in_use.push_back(&c);
        else if (missing_inputs(nodes, c.inputs, c.order).empty()) ready.push_back(&c);
        else blocked.push_back(&c);
      }
      if (ready.empty() && blocked.empty() && in_use.empty()) continue;
      ui::group_header(g.title, first);
      first = false;
      for (const FlowNode* c : ready) row(*c, {}, false);
      for (const FlowNode* c : blocked) row(*c, missing_inputs(nodes, c->inputs, c->order), false);
      shown += static_cast<int>(ready.size() + blocked.size());
      if (!in_use.empty()) {
        ImGui::PushID(g.title);
        const bool open = searching || ImGui::TreeNodeEx("In use: add another", ImGuiTreeNodeFlags_NoTreePushOnOpen);
        if (open) {
          for (const FlowNode* c : in_use) row(*c, {}, true);
        }
        ImGui::PopID();
        shown += static_cast<int>(in_use.size());
      }
    }
    if (shown == 0) ui::caption(searching ? "Nothing matches \"%s\"." : "Nothing of this kind in this build.%s", searching ? add_filter_ : "");
    ImGui::Spacing();
    ui::caption("To swap a step's component for another that produces the same: its card's \"Component\".");
    ui::end_card();
  }

  /// About a step, at the bottom of its card (Settings · Data pipeline): collapsed at first; open,
  /// a box that scrolls past a height, with what kind of component it is, what it reads and produces
  /// (outputs open their definitions), and how it works. The rest is in Settings, Plugins.
  void draw_step_help(const oi::Json* entry) {
    if (!entry) return;
    const std::string id = entry->value("id", "");
    ImGui::Spacing();
    if (open_step_help_) ImGui::SetNextItemOpen(true, ImGuiCond_Once);  // --step-help, for screenshots
    if (!ImGui::CollapsingHeader("About this step")) return;
    ImGui::SetNextWindowSizeConstraints(ImVec2(0, 0), ImVec2(FLT_MAX, 360));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
    ImGui::BeginChild("##stephelp", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    const std::string kind = entry->value("kind", "");
    const oi::Json* k = kind_entry(kind);
    ImGui::PushFont(ui::fonts().mono);
    ImGui::TextColored(col::vec(col::kTextDim), "%s", id.c_str());
    ImGui::PopFont();
    if (k) {
      ImGui::SameLine(0, 12);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", k->value("one", kind).c_str());
      ImGui::SameLine(0, 12);
      ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
      if (ImGui::Selectable("What's this?", false, 0, ImVec2(ImGui::CalcTextSize("What's this?").x, 0))) show_plugin_page("kind:" + kind);
      ImGui::PopStyleColor();
      if (ImGui::IsItemHovered()) ui::tooltip("%s: %s. Opens it in Settings, Plugins.", k->value("name", kind).c_str(), k->value("short", "").c_str());
    }
    std::string& open_output = step_help_output_[id];
    draw_component_io(*entry, open_output);
    const std::string dev = entry->value("developer", "");
    if (!dev.empty()) {
      ImGui::Spacing();
      ui::card_title("How it works");
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", dev.c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::Spacing();
    ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
    if (ImGui::Selectable("Its page in Plugins", false, 0, ImVec2(ImGui::CalcTextSize("Its page in Plugins").x, 0))) {
      show_plugin_page(id);
    }
    ImGui::PopStyleColor();
    ImGui::EndChild();
  }

  /// A step's settings, inside its card. Per-eye subject parameters are set in Eyes, so they're
  /// only named here.
  void draw_step_settings(const oi::Json* entry, const StepView& step, const std::map<std::string, std::string>& owners) {
    if (!entry || !entry->contains("settings")) return;
    const auto descs = client_->settings()->descriptors();
    const auto snap = client_->settings()->snapshot();
    std::vector<std::string> per_eye;
    bool any = false;
    const std::set<std::string> folders = step_folders(step, *entry);
    std::map<std::string, std::vector<int>> in_folder;  // a folder's settings, drawn after the rest
    for (const auto& st : (*entry)["settings"]) {
      // Its own settings, under the step's ID; a shared one in the card of the last step that has it.
      const std::string path = step_path(step, st.value("path", ""));
      if (path.rfind(step_prefix(step), 0) != 0) {
        const auto it = owners.find(path);
        if (it != owners.end() && it->second != step.id) continue;
      }
      if (st.value("per_eye", false)) {
        // A subject parameter (it declares a preview): set in Eyes, only named here.
        if (st.contains("preview") && !st["preview"].is_null()) {
          per_eye.push_back(humanize(path.substr(path.rfind('.') + 1)));
          continue;
        }
        // Per eye but not a subject parameter (where each eye's camera is): a row per eye, here.
        for (const char* eye : {"left", "right"}) {
          const int idx = client_->settings()->index_of(path + "." + eye);
          if (idx < 0 || idx >= snap->size()) continue;
          if (!any) {
            ImGui::Spacing();
            if (!ImGui::BeginTable("##stepsettings", 2, ImGuiTableFlags_SizingStretchProp)) return;
            ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            any = true;
          }
          const auto& d = descs[static_cast<std::size_t>(idx)];
          const std::string base = d.label.empty() ? humanize(path.substr(path.rfind('.') + 1)) : d.label;
          draw_setting_row(d, snap->value(idx), base + ", " + eye);
        }
        continue;
      }
      const int idx = client_->settings()->index_of(path);
      if (idx < 0 || idx >= snap->size()) continue;
      if (const auto& st = descs[static_cast<std::size_t>(idx)].standard; st == "source.frame_rate" || st == "source.trigger") continue;  // drawn above (the source's card), as in the Rig
      if (const std::string folder = step_folder(step, path); folders.count(folder) > 0) {
        in_folder[folder].push_back(idx);
        continue;
      }
      if (!any) {
        ImGui::Spacing();
        if (!ImGui::BeginTable("##stepsettings", 2, ImGuiTableFlags_SizingStretchProp)) return;
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        any = true;
      }
      draw_setting_row(descs[static_cast<std::size_t>(idx)], snap->value(idx), humanize(path.substr(path.rfind('.') + 1)));
    }
    if (any) ImGui::EndTable();
    // A folder of its own settings: a heading with what the step says it is, then its rows.
    const oi::Json notes = entry->value("setting_folders", oi::Json::object());
    for (const auto& [folder, rows] : in_folder) {
      ImGui::Spacing();
      ImGui::TextUnformatted(humanize(folder).c_str());
      if (const std::string note = notes.value(folder, std::string()); !note.empty()) {
        ImGui::SameLine(0, 10);
        ui::caption("%s", note.c_str());
      }
      ImGui::PushID(folder.c_str());
      if (ImGui::BeginTable("##stepfolder", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        for (const int idx : rows) {
          const auto& d = descs[static_cast<std::size_t>(idx)];
          draw_setting_row(d, snap->value(idx), humanize(d.path.substr(d.path.rfind('.') + 1)));
        }
        ImGui::EndTable();
      }
      ImGui::PopID();
    }
    if (!per_eye.empty()) {
      std::string list;
      for (const auto& n : per_eye) list += (list.empty() ? "" : ", ") + n;
      ui::caption("Per eye, in the Eyes tab: %s.", list.c_str());
    }
  }

  /// The source's settings in its card (the PI, 2026-11-14): open rows, no sections to open and no
  /// search (the Settings view has one). The source's own, then each camera's: what it sees, the region
  /// of each eye it sees, its controls, as the Settings view's Rig group has them (its rig numbers are
  /// in Settings, Rig).
  void draw_source_settings() {
    const auto blocks = all_settings_blocks();
    const auto settings_view = client_->settings();
    const auto& descs = settings_view->descriptors();
    bool in_cameras = false;
    for (std::size_t b = 0; b < blocks.size(); ++b) {
      const AllBlock& blk = blocks[b];
      if (blk.level == 0) {
        if (in_cameras) break;
        in_cameras = blk.title == "Rig";
        continue;
      }
      // Only the source's own rows (the PI, 2026-11-24): the cameras' are in the Cameras tab and the Rig.
      if (!in_cameras || blk.role != "source" || blk.rows.empty()) continue;
      // The device's rows; a simulator's world (the subject, its look, the image) is in the Rig, folded.
      std::vector<char> show(blk.rows.size(), 1);
      for (std::size_t r = 0; r < blk.rows.size(); ++r) {
        const auto& d = descs[static_cast<std::size_t>(blk.rows[r].idx[0])];
        show[r] = !d.simulation && d.standard != "source.frame_rate" && d.standard != "source.trigger";  // the two are drawn above, in the source's card, as in the Rig
      }
      ImGui::PushID(static_cast<int>(b));
      draw_all_rows(blk, show);
      ImGui::PopID();
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ui::caption("What each camera sees, its eye regions, where its ROI is and its gain: the Cameras tab. Its exposure, place, lens and ROI size, "
                "the lights and a simulated world: the Rig.");
    ImGui::PopTextWrapPos();
  }

  /// A simulator's world in Settings · Rig, folded and grouped by the sections it declares (ParamDesc::simulation): its subject, its
  /// look and its image. Nothing when the source is not a simulator.
  void draw_simulation_settings() {
    const auto blocks = all_settings_blocks();
    const auto settings_view = client_->settings();
    const auto& descs = settings_view->descriptors();
    std::vector<std::string> sections;
    auto rows_of = [&](auto&& each) {
      bool in_cameras = false;
      for (std::size_t b = 0; b < blocks.size(); ++b) {
        const AllBlock& blk = blocks[b];
        if (blk.level == 0) {
          if (in_cameras) break;
          in_cameras = blk.title == "Rig";
          continue;
        }
        if (!in_cameras || blk.role != "source" || blk.rows.empty()) continue;
        each(b, blk);
      }
    };
    rows_of([&](std::size_t, const AllBlock& blk) {
      for (const auto& row : blk.rows) {
        const auto& d = descs[static_cast<std::size_t>(row.idx[0])];
        if (d.simulation && std::find(sections.begin(), sections.end(), d.section) == sections.end()) sections.push_back(d.section);
      }
    });
    if (sections.empty()) return;
    ui::begin_card("rigsimulation");
    if (ImGui::CollapsingHeader("Simulation: the simulated eye, head and image")) {
      ImGui::PushTextWrapPos(0);
      ui::caption("The simulated world the source draws, not the device: the subject, its look and the image. Tests and demos change "
                  "them; a profile keeps them.");
      ImGui::PopTextWrapPos();
      bool first = true;
      for (const auto& section : sections) {
        ui::group_header(section.empty() ? "Simulation" : section.c_str(), first);
        first = false;
        ImGui::PushID(section.c_str());
        rows_of([&](std::size_t b, const AllBlock& blk) {
          std::vector<char> show(blk.rows.size(), 0);
          for (std::size_t r = 0; r < blk.rows.size(); ++r) {
            const auto& d = descs[static_cast<std::size_t>(blk.rows[r].idx[0])];
            show[r] = d.simulation && d.section == section;
          }
          ImGui::PushID(static_cast<int>(b));
          draw_all_rows(blk, show);
          ImGui::PopID();
        });
        ImGui::PopID();
      }
    }
    ui::end_card();
  }

  /// The components that could take a step's place: of the same kind, producing something it does.
  std::vector<std::string> alternatives(const StepView& step) {
    std::vector<std::string> out;
    const oi::Json* mine = catalog_entry(step.component);
    if (!mine) return out;
    std::set<std::string> produces;
    for (const auto& o : mine->value("outputs", oi::Json::array())) produces.insert(o.value("id", ""));
    for (const auto& p : catalog()) {
      if (p.value("kind", "") != mine->value("kind", "") || p.value("id", "") == step.component) continue;
      bool overlaps = false;
      for (const auto& o : p.value("outputs", oi::Json::array())) overlaps = overlaps || produces.count(o.value("id", "")) > 0;
      if (overlaps) out.push_back(p.value("id", ""));
    }
    return out;
  }

  /// The card of a step whose component isn't here (PLUGINS-SPEC 21.4): why, and the ways on: another
  /// component of its list in its place, or out.
  void draw_missing_step(const StepView& step, bool can_change) {
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(col::vec(col::kBad), "Not available. %s", step.why.c_str());
    ui::caption("The profile loads with it, but tracking can't start until it's replaced or removed. Its settings "
                "and connections are kept as the profile has them, and saved with it.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // The components that could take its place: those of its list (its outputs aren't known).
    const std::string kind = step.list == "frameset" ? "frame_set_stage" : step.list == "eye" ? "eye_stage" : step.list;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::vec(col::kTextDim), "Replace with");
    ImGui::SameLine(0, 12);
    ImGui::SetNextItemWidth(260);
    ImGui::BeginDisabled(!can_change);
    if (ImGui::BeginCombo("##replace", "Choose a component")) {
      for (const auto& p : catalog()) {
        if (p.value("kind", "") != kind) continue;
        const std::string id = p.value("id", "");
        if (ImGui::Selectable(p.value("name", id).c_str(), false)) {
          try {
            const oi::Json r = client_->call("pipeline.replace", {{"step", step.id}, {"component", id}});
            if (r.contains("step")) selected_step_ = r.at("step").get<std::string>();
          } catch (const std::exception& e) {
            notify(e.what(), true);
          }
        }
        if (ImGui::IsItemHovered()) ui::tooltip("%s\n%s", p.value("user", "").c_str(), id.c_str());
      }
      ImGui::EndCombo();
    }
    ImGui::EndDisabled();
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::BeginDisabled(!can_change);
    if (ui::icon_button("remove", Icon::Close, "Remove this step", Tone::Neutral)) {
      if (run("pipeline.remove", {{"step", step.id}})) selected_step_.clear();
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip(can_change ? "Take this step out of the profile, with its settings." : "Steps change while stopped or tracking, not while recording or calibrating.");
    }
  }

  /// A step's card (UI-SPEC 4, PLUGINS-SPEC 18): what it does, its component (another that produces
  /// the same can take its place), where each input comes from, what reads its outputs, its
  /// settings.
  void draw_step_card(const StepView& step, const std::vector<StepView>& steps,
                      const std::vector<FlowNode>& nodes, const std::map<std::string, std::string>& owners, bool can_change) {
    const oi::Json* entry = catalog_entry(step.component);
    const std::string plugin_name = entry ? entry->value("name", step.component) : step.component;
    auto step_name = [&](const std::string& id) {
      if (id == "source") return std::string("Source");  // the source's own outputs (PLUGINS-SPEC 9.1)
      for (const auto& s : steps) {
        if (s.id != id) continue;
        const oi::Json* e = catalog_entry(s.component);
        const std::string n = e ? e->value("name", s.component) : s.component;
        return s.id == s.component ? n : n + " (" + s.id + ")";
      }
      return id;
    };
    ImGui::PushID(step.id.c_str());
    ui::begin_card("step");
    ImGui::PushFont(ui::fonts().title);
    ImGui::TextUnformatted(step_name(step.id).c_str());
    ImGui::PopFont();
    // Remove, at the top right of the card where it's found (the PI, 2026-11-24).
    {
      const float rw = ImGui::CalcTextSize("Remove").x + 44.0f;
      ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - rw);
      ImGui::BeginDisabled(!can_change);
      if (ui::icon_button("remove", Icon::Close, "Remove", Tone::Ghost, true, 0, rw)) {
        if (run("pipeline.remove", {{"step", step.id}})) selected_step_.clear();
      }
      ImGui::EndDisabled();
      if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ui::tooltip(can_change ? "Take this step out of the pipeline. What read its outputs reads them from another step "
                                 "that produces them, if there is one."
                               : "Steps change only while stopped.");
      }
    }
    if (step.missing) {
      draw_missing_step(step, can_change);
      ui::end_card();
      ImGui::PopID();
      ImGui::Spacing();
      return;
    }
    ImGui::PushTextWrapPos(0);
    ui::caption("%s", entry ? entry->value("user", "").c_str() : "");
    if (step.list == "frameset") ui::caption("Works on the whole frame, before the eye steps.");
    if (step.reads_ahead) {
      // A lookahead is a delay (PLUGINS-SPEC 23.3): said plainly, with the numbers.
      ui::caption("Reads %g ms back and %g ms ahead, so it runs %g ms behind the newest frame, on its own thread: "
                  "it never delays tracking. Its outputs reach the recording and the plots %g ms after the others, "
                  "stamped with their sample's time (remote streams don't have them yet); what doesn't read them "
                  "doesn't wait.%s",
                  step.past_ms, step.lookahead_ms, step.delay_ms, step.delay_ms,
                  step.reprocessing_ms > step.lookahead_ms ? " Reprocessing a recording, it reads further ahead (see the recording's sidecar)." : "");
    }
    if (step.list == "analysis") {
      ui::caption("Runs on its own thread, after each sample is sent: it never delays tracking. Its events "
                  "reach the recording and remote clients a moment after the sample.");
    }
    if (step.list == "calibration" && entry && entry->contains("procedures")) {
      std::string procs;
      for (const auto& pc : (*entry)["procedures"]) procs += (procs.empty() ? "" : " · ") + pc.value("name", "");
      ui::caption("Calibrated by: %s, in the Calibrate tab while tracking.", procs.c_str());
    }
    ImGui::PopTextWrapPos();
    for (const auto& n : nodes) {
      if (n.id != step.id || n.kind == FlowKind::Camera) continue;
      for (const auto& m : missing_for(nodes, n)) draw_missing_input(m, n.order, can_change);
    }
    ImGui::Spacing();

    // Which component does it: another that produces the same can take its place.
    const auto others = alternatives(step);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::vec(col::kTextDim), "Component");
    ImGui::SameLine(0, 12);
    if (!others.empty()) {
      ImGui::SetNextItemWidth(260);
      ImGui::BeginDisabled(!can_change);
      if (ImGui::BeginCombo("##by", plugin_name.c_str())) {
        ImGui::Selectable(plugin_name.c_str(), true);
        for (const auto& o : others) {
          const oi::Json* e = catalog_entry(o);
          if (ImGui::Selectable(e ? e->value("name", o).c_str() : o.c_str(), false)) {
            try {
              const oi::Json r = client_->call("pipeline.replace", {{"step", step.id}, {"component", o}});
              if (r.contains("step")) selected_step_ = r.at("step").get<std::string>();
            } catch (const std::exception& e) {
              notify(e.what(), true);
            }
          }
          if (ImGui::IsItemHovered() && e) ui::tooltip("%s\n%s", e->value("user", "").c_str(), o.c_str());
        }
        ImGui::EndCombo();
      }
      ImGui::EndDisabled();
    } else {
      ImGui::TextUnformatted(plugin_name.c_str());
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) && entry) {
      ui::tooltip("%s\n%s", entry->value("user", "").c_str(), step.component.c_str());
    }

    // Where each input comes from (PLUGINS-SPEC 18.3): a choice when more than one step could
    // feed it, or None for an optional one.
    if (!step.inputs.empty()) {
      ImGui::Spacing();
      ui::card_title("Inputs");
      if (ImGui::BeginTable("##inputs", 2, ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn("input", ImGuiTableColumnFlags_WidthStretch, 0.4f);
        ImGui::TableSetupColumn("from", ImGuiTableColumnFlags_WidthStretch, 0.6f);
        for (const auto& in : step.inputs) {
          ImGui::PushID(in.id.c_str());
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::AlignTextToFramePadding();
          ImGui::TextColored(col::vec(col::kTextDim), "%s%s", in.name.c_str(), in.required ? "" : " (optional)");
          if (ImGui::IsItemHovered()) ui::tooltip("%s", in.id.c_str());
          ImGui::TableNextColumn();
          const std::string current = in.from.empty() ? std::string(in.required ? "Nothing produces it" : "None")
                                                      : step_name(in.from);
          const bool choice = in.candidates.size() > 1 || (!in.required && !in.candidates.empty());
          if (choice) {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::BeginDisabled(!can_change);
            if (ImGui::BeginCombo("##from", current.c_str())) {
              for (const auto& c : in.candidates) {
                if (ImGui::Selectable(step_name(c).c_str(), c == in.from)) {
                  run("pipeline.connect", {{"step", step.id}, {"input", in.id}, {"from", c}});
                }
              }
              if (!in.required && ImGui::Selectable("None", in.from.empty())) {
                run("pipeline.connect", {{"step", step.id}, {"input", in.id}, {"from", nullptr}});
              }
              ImGui::EndCombo();
            }
            ImGui::EndDisabled();
          } else {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(current.c_str());
          }
          ImGui::PopID();
        }
        ImGui::EndTable();
      }
    }
    // What reads its outputs.
    if (entry && entry->contains("outputs") && !(*entry)["outputs"].empty()) {
      std::string readers;
      for (const auto& s : steps) {
        for (const auto& in : s.inputs) {
          if (in.from == step.id && readers.find(step_name(s.id)) == std::string::npos) {
            readers += (readers.empty() ? "" : ", ") + step_name(s.id);
          }
        }
      }
      ImGui::PushTextWrapPos(0);
      ui::caption("Read by: %s.", readers.empty() ? "no step (the recording and streams take it)" : readers.c_str());
      ImGui::PopTextWrapPos();
    }

    draw_step_settings(entry, step, owners);
    draw_step_help(entry);
    ui::end_card();
    ImGui::PopID();
    ImGui::Spacing();
  }

  void select_help(const std::string& what) {
    help_selected_ = what;
    help_output_.clear();
    help_scroll_top_ = true;
  }

  /// What the core is, in a line (its page in Plugins and its row's tooltip).
  static constexpr const char* kCoreLine =
      "Always there: the engine, the files it plays, the synthetic eyes, and one infrared path that tracks, "
      "calibrates and measures torsion";

  /// A plugin found, as plugins.list gives it; nullptr for the core.
  const oi::Json* plugin_module(const std::string& name) {
    for (const auto& m : plugin_modules()) {
      if (m.value("name", "") == name && m.value("status", "") != "skipped") return &m;
    }
    return nullptr;
  }
  std::string group_title(const std::string& name) { return name == "core" ? "Core" : plugin_title(name); }
  /// What a plugin that's on gives that the catalog doesn't describe yet (its sources and file
  /// readers), by ID; empty for the core or an off plugin.
  std::string undescribed(const oi::Json* m) {
    std::string more;
    if (m == nullptr || !m->value("on", true)) return more;
    for (const auto& id : m->value("components", std::vector<std::string>{})) {
      if (catalog_entry(id) == nullptr) more += (more.empty() ? "" : ", ") + id;
    }
    return more;
  }
  /// A plugin's components in the catalog (the core's for "core"), by kind in the order frames go
  /// through them, each kind in the catalog's order; one of a kind not listed comes last.
  std::vector<const oi::Json*> components_of(const std::string& group) {
    std::vector<const oi::Json*> out;
    auto known = [&](const std::string& kind) { return kind_entry(kind) != nullptr; };
    for (const auto& k : kinds()) {
      for (const auto& p : catalog()) {
        if (p.value("plugin", "core") == group && p.value("kind", "") == k.value("kind", "")) out.push_back(&p);
      }
    }
    for (const auto& p : catalog()) {
      if (p.value("plugin", "core") == group && !known(p.value("kind", ""))) out.push_back(&p);
    }
    return out;
  }

  /// A component in a list of the Plugins tab: its name, a dot when it's in use, and with `with_kind` its kind,
  /// faint at the right where the name leaves room; click to open it.
  void help_list_item(const oi::Json& p, bool with_kind = false) {
    const std::string id = p.value("id", "");
    const std::string name = p.value("name", id);
    const bool used = component_in_use(id, p);
    const oi::Json* k = kind_entry(p.value("kind", ""));
    const std::string kind = k != nullptr ? k->value("one", "") : p.value("kind", "");
    ImGui::PushID(id.c_str());
    if (ImGui::Selectable(name.c_str(), id == help_selected_)) select_help(id);
    const ImVec2 b = ImGui::GetItemRectMax();
    const ImVec2 a = ImGui::GetItemRectMin();
    float right = b.x - 4;
    if (used) {
      ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(right - 6, (a.y + b.y) * 0.5f), 3.5f, col::kGood);
      right -= 16;
    }
    if (with_kind && !kind.empty()) {
      ImFont* small = ui::fonts().small;
      const float px = small->FontSize * ImGui::GetIO().FontGlobalScale;
      const float w = small->CalcTextSizeA(px, FLT_MAX, 0, kind.c_str()).x;
      if (a.x + ImGui::CalcTextSize(name.c_str()).x + 12 + w < right) {
        ImGui::GetWindowDrawList()->AddText(small, px, ImVec2(right - w, (a.y + b.y - px) * 0.5f), col::kTextFaint,
                                            kind.c_str());
      }
    }
    if (ImGui::IsItemHovered()) {
      ui::tooltip("%s · %s%s\n%s", id.c_str(), kind.c_str(), used ? " (in use)" : "", p.value("description", "").c_str());
    }
    ImGui::PopID();
  }

  /// A plugin's page, or the core's: what it is, whether it's on, and its components by kind.
  void draw_group_help(const std::string& g) {
    draw_group_header(g);
    draw_group_components(g, true);
  }

  /// A plugin's (or the core's) title, ID, whether it's on, where it's from and what uses it.
  void draw_group_header(const std::string& g) {
    const oi::Json* m = plugin_module(g);
    ImGui::PushFont(ui::fonts().large);
    ImGui::TextUnformatted(group_title(g).c_str());
    ImGui::PopFont();
    if (m != nullptr) {
      ImGui::PushFont(ui::fonts().mono);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", g.c_str());
      ImGui::PopFont();
      ImGui::SameLine(0, 12);
      const std::string version = m->value("version", "");
      ImGui::TextColored(col::vec(col::kTextDim), "%s  ·  %s%s", m->value("on", true) ? "on" : "off",
                         m->value("shipped", false) ? "shipped with OpenIris 2" : "added on this computer",
                         version.empty() ? "" : ("  ·  version " + version).c_str());
    } else {
      ImGui::TextColored(col::vec(col::kTextDim), "%s", "always on");
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(m != nullptr ? m->value("description", "").c_str() : (std::string(kCoreLine) + ".").c_str());
    if (m != nullptr) {
      const bool is_on = m->value("on", true);
      const std::string status = m->value("status", "");
      if (is_on && (status == "refused" || status == "failed")) {
        ImGui::TextColored(col::vec(col::kWarn), "Can't load: %s", m->value("reason", "").c_str());
      }
      const std::string state = status == "loaded" || status == "built in"
                                    ? (is_on ? "Loaded" : "Loaded, off: it isn't loaded at the next start")
                                : status == "not loaded" ? "Not loaded: it was off when OpenIris started"
                                                         : "";
      if (!state.empty()) ui::caption("%s", state.c_str());
      const std::string file = m->value("file", "");
      ui::caption("From: %s", file.empty() ? "built into this program" : file.c_str());
      const auto in_use = m->value("in_use", std::vector<std::string>{});
      if (is_on && !in_use.empty()) {
        std::string uses;
        for (const auto& u : in_use) uses += (uses.empty() ? "" : ", ") + u;
        ui::caption("Used by the profile: %s", uses.c_str());
      }
    }
    ImGui::PopTextWrapPos();
  }

  /// A plugin's components by kind, each a line that opens its page, with its description beside it
  /// (`describe`) or on hover; what an off plugin gives, by ID.
  void draw_group_components(const std::string& g, bool describe) {
    const oi::Json* m = plugin_module(g);
    ImGui::Spacing();
    ui::card_title("Components");
    if (m != nullptr && !m->value("on", true)) {
      ImGui::PushTextWrapPos(0);
      ui::caption("%s", "Off on this computer: it isn't loaded, so its components aren't described or offered. Turn it "
                        "on with its switch in the list.");
      std::string gives;
      for (const auto& id : m->value("components", std::vector<std::string>{})) gives += (gives.empty() ? "" : ", ") + id;
      if (!gives.empty()) ImGui::TextColored(col::vec(col::kTextDim), "It gives %s.", gives.c_str());
      ImGui::PopTextWrapPos();
      draw_group_profiles(g);
      return;
    }
    const auto components = components_of(g);
    std::string last_kind = "-";
    for (const oi::Json* p : components) {
      const std::string kind = p->value("kind", "");
      if (kind != last_kind) {
        const oi::Json* k = kind_entry(kind);
        ImGui::Spacing();
        ui::caption("%s", k != nullptr ? k->value("name", kind).c_str() : kind.c_str());
        last_kind = kind;
      }
      help_list_item(*p);
      if (describe) {
        ImGui::SameLine(0, 12);
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col::vec(col::kTextDim), "%s", p->value("description", "").c_str());
        ImGui::PopTextWrapPos();
      }
    }
    if (const std::string more = undescribed(m); !more.empty()) {
      ImGui::Spacing();
      ImGui::PushTextWrapPos(0);
      ui::caption("Sources and file readers, not described here yet: %s.", more.c_str());
      ImGui::PopTextWrapPos();
    } else if (components.empty()) {
      ui::caption("%s", "None described here.");
    }
    ImGui::Spacing();
    ui::dot_text(col::kGood, "%s", "in use in this profile");
    draw_group_profiles(g);
  }

  /// A profile a plugin brings, on the right: its name, who brings it, what it is, and what it needs that is off.
  void draw_profile_help(const std::string& name) {
    for (const auto& p : profiles()) {
      if (p.name != name) continue;
      ImGui::PushFont(ui::fonts().large);
      ImGui::TextUnformatted(p.name.c_str());
      ImGui::PopFont();
      ImGui::TextColored(col::vec(col::kTextDim), "A profile from %s", p.plugin.empty() ? "Demo" : plugin_title(p.plugin).c_str());
      ImGui::Spacing();
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(p.description.empty() ? "No description." : p.description.c_str());
      if (!p.needs.empty()) ImGui::TextColored(col::vec(col::kWarn), "Needs %s.", needs_text(p.needs).c_str());
      ImGui::PopTextWrapPos();
      return;
    }
  }

  /// The profiles a plugin brings (PLUGINS-SPEC 22.4), under its components: each a line that shows what it is on the right.
  void draw_group_profiles(const std::string& g) {
    if (g.empty()) return;
    std::vector<const oi::ProfileInfo*> mine;
    const auto list = profiles();
    for (const auto& p : list) {
      if (p.built_in && p.plugin == (g == "core" ? std::string() : g)) mine.push_back(&p);
    }
    ImGui::Spacing();
    ui::card_title("Profiles");
    if (mine.empty()) {
      const oi::Json* m = plugin_module(g);
      ui::caption("%s", m != nullptr && !m->value("on", true) ? "Not listed while the plugin is off: the profiles it brings come with it when it loads." : "None.");
      return;
    }
    for (const oi::ProfileInfo* p : mine) {
      ImGui::PushID(p->name.c_str());
      ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
      if (ImGui::Selectable(p->name.c_str(), help_selected_ == "profile:" + p->name, 0, ImVec2(ImGui::CalcTextSize(p->name.c_str()).x, 0))) {
        select_help("profile:" + p->name);
      }
      ImGui::PopStyleColor();
      ImGui::PopID();
    }
  }

  /// The overview: plugins and components, the order frames go through the kinds of components,
  /// and what each kind is.
  void draw_help_overview() {
    ImGui::PushFont(ui::fonts().large);
    ImGui::TextUnformatted("Plugins and components");
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(
        "Everything OpenIris 2 measures is done by components: each says what it reads and what it produces, by "
        "name (oi/pupil/center: the pupil's center). The core's are always there; the others come from plugins, "
        "each turned on or off as a whole in Settings, Plugins. A profile uses components as its steps, and they "
        "have to fit together: what one reads, a step before it must produce. A frame goes through the kinds of "
        "components in this order:");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    // The order, as a line of steps (on two lines when the window is narrow).
    {
      std::vector<std::string> steps{"Source"};
      for (const auto& k : kinds()) steps.push_back(k.value("name", ""));
      steps.push_back("recording, remote clients, the screen");
      const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
      for (std::size_t i = 0; i < steps.size(); ++i) {
        if (i > 0) {
          ImGui::SameLine(0, 6);
          ImGui::TextColored(col::vec(col::kTextFaint), "%s", ">");
          const float need = 6 + ImGui::CalcTextSize(steps[i].c_str()).x;
          if (ImGui::GetItemRectMax().x + need < right) ImGui::SameLine(0, 6);
        }
        const bool kind = i > 0 && i + 1 < steps.size();
        ImGui::TextColored(col::vec(kind ? col::kText : col::kTextDim), "%s", steps[i].c_str());
      }
    }
    ImGui::Spacing();
    ImGui::Spacing();
    for (const auto& k : kinds()) {
      const std::string kind = k.value("kind", "");
      ImGui::PushID(kind.c_str());
      ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
      if (ImGui::Selectable(k.value("name", kind).c_str(), false, 0, ImVec2(ImGui::CalcTextSize(k.value("name", kind).c_str()).x, 0))) {
        select_help("kind:" + kind);
      }
      ImGui::PopStyleColor();
      ImGui::SameLine(0, 10);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", k.value("short", "").c_str());
      ImGui::PushTextWrapPos(0);
      ImGui::TextUnformatted(k.value("user", "").c_str());
      ImGui::PopTextWrapPos();
      ImGui::PopID();
      ImGui::Spacing();
    }
    ui::card_title("Sources");
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(
        "The frames come from a source: cameras, a webcam, video files, a recorded session, or synthetic eyes. "
        "You choose it in Setup; what each camera sees decides which eye it tracks. Sources aren't described "
        "here yet: each plugin's page names its own.");
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ui::caption("A component's page lists what it reads and produces; click an output for its definition. A green "
                "dot: in use in this profile.");
  }

  /// What a kind of component is, and the components of that kind that are on, each with its plugin.
  void draw_kind_help(const oi::Json& k) {
    const std::string kind = k.value("kind", "");
    ImGui::PushFont(ui::fonts().large);
    ImGui::TextUnformatted(k.value("name", kind).c_str());
    ImGui::PopFont();
    ImGui::TextColored(col::vec(col::kTextDim), "%s", k.value("short", "").c_str());
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(k.value("user", "").c_str());
    ImGui::PopTextWrapPos();
    ImGui::Spacing();
    ui::card_title("On this computer");
    int n = 0;
    for (const auto& p : component_catalog_) {
      if (p.value("kind", "") != kind) continue;
      ++n;
      help_list_item(p);
      ImGui::SameLine(0, 12);
      ImGui::PushTextWrapPos(0);
      ImGui::TextColored(col::vec(col::kTextDim), "%s · %s", group_title(p.value("plugin", "core")).c_str(),
                         p.value("description", "").c_str());
      ImGui::PopTextWrapPos();
    }
    if (n == 0) ui::caption("None.");
    const std::string dev = k.value("developer", "");
    if (!dev.empty()) {
      ImGui::Spacing();
      if (ImGui::CollapsingHeader("How it works (for developers)")) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(dev.c_str());
        ImGui::PopTextWrapPos();
      }
    }
  }

  bool component_in_use(const std::string& id, const oi::Json& /*p*/) {
    for (const auto& s : steps_in_use()) {
      if (s.component == id) return true;
    }
    return false;
  }

  const oi::Json* output_definition(const std::string& id) {
    for (const auto& d : output_definitions()) {
      if (d.value("id", "") == id) return &d;
    }
    return nullptr;
  }

  /// What a component reads and produces (PLUGINS-SPEC 2); clicking an output shows its definition
  /// below (`open_output`: the one shown).
  void draw_component_io(const oi::Json& p, std::string& open_output) {
    // What it reads and produces; an output opens its definition.
    auto io_table = [&](const char* title, const oi::Json& items, bool inputs) {
      ImGui::Spacing();
      ui::card_title(title);
      if (!items.is_array() || items.empty()) {
        ui::caption("Nothing declared.");
        return;
      }
      if (!ImGui::BeginTable(title, inputs ? 3 : 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) return;
      // Fixed proportions: in a narrow card the notes would otherwise wrap a word per line.
      ImGui::TableSetupColumn("id", ImGuiTableColumnFlags_WidthStretch, 0.45f);
      if (inputs) ImGui::TableSetupColumn("required", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("required").x + 6);
      ImGui::TableSetupColumn("note", ImGuiTableColumnFlags_WidthStretch, 0.55f);
      for (const auto& it : items) {
        const std::string oid = it.value("id", "");
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        const oi::Json* def = output_definition(oid);
        ImGui::PushFont(ui::fonts().mono);
        if (def) {
          ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
          if (ImGui::Selectable(oid.c_str(), open_output == oid, ImGuiSelectableFlags_None, ImVec2(0, 0))) {
            open_output = open_output == oid ? std::string() : oid;
          }
          ImGui::PopStyleColor();
        } else {
          ImGui::TextUnformatted(oid.c_str());
        }
        ImGui::PopFont();
        if (def && ImGui::IsItemHovered()) ui::tooltip("%s: %s", def->value("name", oid).c_str(), def->value("user", "").c_str());
        if (inputs) {
          ImGui::TableNextColumn();
          const bool required = it.value("required", true);
          ImGui::TextColored(col::vec(required ? col::kText : col::kTextDim), required ? "required" : "can use");
        }
        ImGui::TableNextColumn();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col::vec(col::kTextDim), "%s", it.value("note", "").c_str());
        ImGui::PopTextWrapPos();
      }
      ImGui::EndTable();
    };
    io_table("Reads", p.value("inputs", oi::Json::array()), true);
    io_table("Produces", p.value("outputs", oi::Json::array()), false);

    // The definition of the output clicked.
    if (!open_output.empty()) {
      if (const oi::Json* def = output_definition(open_output)) {
        ImGui::Spacing();
        ImGui::PushStyleColor(ImGuiCol_ChildBg, col::kPanel);
        ImGui::BeginChild("##def", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
        ImGui::PopStyleColor();
        ImGui::Text("%s", def->value("name", open_output).c_str());
        ImGui::SameLine(0, 10);
        ImGui::PushFont(ui::fonts().mono);
        ImGui::TextColored(col::vec(col::kTextDim), "%s  (%s, %s)", open_output.c_str(), def->value("kind", "").c_str(),
                           def->value("status", "").c_str());
        ImGui::PopFont();
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(def->value("user", "").c_str());
        ui::caption("%s", def->value("developer", "").c_str());
        ImGui::PopTextWrapPos();
        if (def->contains("fields") && (*def)["fields"].is_array() &&
            ImGui::BeginTable("##fields", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
          for (const auto& f : (*def)["fields"]) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(f.value("name", f.value("id", "")).c_str());
            ImGui::TableNextColumn();
            ImGui::PushFont(ui::fonts().mono);
            ImGui::TextColored(col::vec(col::kTextDim), "%s", f.value("type", "").c_str());
            ImGui::PopFont();
            ImGui::TableNextColumn();
            ImGui::TextColored(col::vec(col::kTextDim), "%s", f.value("units", "").c_str());
          }
          ImGui::EndTable();
        }
        ImGui::EndChild();
      }
    }

  }

  void draw_component_help(const oi::Json& p) {
    const std::string id = p.value("id", "");
    ImGui::PushFont(ui::fonts().large);
    ImGui::TextUnformatted(p.value("name", id).c_str());
    ImGui::PopFont();
    const std::string kind = p.value("kind", "");
    const oi::Json* k = kind_entry(kind);
    std::string where = k ? k->value("one", kind) : kind;
    if (p.contains("causal")) where += p["causal"].get<bool>() ? ", works live" : ", needs the whole recording";
    ImGui::PushFont(ui::fonts().mono);
    ImGui::TextColored(col::vec(col::kTextDim), "%s", id.c_str());
    ImGui::PopFont();
    ImGui::SameLine(0, 12);
    ImGui::TextColored(col::vec(col::kTextDim), "%s%s", where.c_str(), component_in_use(id, p) ? "  ·  in use" : "");
    if (k) {
      // What this kind of component is: its own page.
      ImGui::SameLine(0, 12);
      const std::string link = "What's this?";
      ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
      if (ImGui::Selectable(link.c_str(), false, 0, ImVec2(ImGui::CalcTextSize(link.c_str()).x, 0))) select_help("kind:" + kind);
      ImGui::PopStyleColor();
      if (ImGui::IsItemHovered()) ui::tooltip("%s: %s.", k->value("name", kind).c_str(), k->value("short", "").c_str());
    }
    {
      // The plugin that gives it (or the core): its page.
      const std::string g = p.value("plugin", "core");
      ImGui::SameLine(0, 12);
      ImGui::TextColored(col::vec(col::kTextDim), "%s", "from");
      ImGui::SameLine(0, 4);
      const std::string link = group_title(g);
      ImGui::PushStyleColor(ImGuiCol_Text, col::kAccent);
      if (ImGui::Selectable(link.c_str(), false, 0, ImVec2(ImGui::CalcTextSize(link.c_str()).x, 0))) select_help("plugin:" + g);
      ImGui::PopStyleColor();
      if (ImGui::IsItemHovered()) ui::tooltip("%s", g == "core" ? "The core: always there. Click: its page." : "The plugin that gives it. Click: its page.");
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(p.value("user", "").c_str());
    ImGui::PopTextWrapPos();

    draw_component_io(p, help_output_);

    // Settings.
    ImGui::Spacing();
    ui::card_title("Settings");
    const oi::Json settings = p.value("settings", oi::Json::array());
    if (settings.empty()) {
      ui::caption("None.");
    } else if (ImGui::BeginTable("##settings", 3, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_RowBg)) {
      ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthStretch, 0.32f);
      ImGui::TableSetupColumn("default", ImGuiTableColumnFlags_WidthStretch, 0.2f);
      ImGui::TableSetupColumn("help", ImGuiTableColumnFlags_WidthStretch, 0.48f);
      for (const auto& st : settings) {
        const std::string path = st.value("path", "");
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(humanize(path.substr(path.rfind('.') + 1)).c_str());
        std::string tags;
        if (st.value("per_eye", false)) tags += "per eye";
        if (const std::string live = st.value("live", std::string("recording")); live != "recording") {
          tags += std::string(tags.empty() ? "" : " · ") + (live == "idle" ? "while idle" : "not while recording");
        }
        const std::string preview = st.contains("preview") ? preview_words(st["preview"], output_definitions()) : std::string();
        if (!preview.empty()) tags += std::string(tags.empty() ? "" : " · ") + "in Eyes";
        if (!tags.empty()) ui::caption("%s", tags.c_str());
        if (ImGui::IsItemHovered()) ui::tooltip("%s%s%s", path.c_str(), preview.empty() ? "" : "\n", preview.c_str());
        ImGui::TableNextColumn();
        std::string def = st.contains("default") ? (st["default"].is_string() ? st["default"].get<std::string>() : st["default"].dump()) : "";
        const std::string units = st.value("units", "");
        if (!units.empty()) def += " " + units;
        ImGui::PushFont(ui::fonts().mono);
        ImGui::TextUnformatted(def.c_str());
        ImGui::PopFont();
        ImGui::TableNextColumn();
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(col::vec(col::kTextDim), "%s", st.value("help", "").c_str());
        ImGui::PopTextWrapPos();
      }
      ImGui::EndTable();
    }

    // For developers: how it works.
    const std::string dev = p.value("developer", "");
    if (!dev.empty()) {
      ImGui::Spacing();
      if (ImGui::CollapsingHeader("How it works (for developers)")) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextUnformatted(dev.c_str());
        ImGui::PopTextWrapPos();
      }
    }
  }

  /// Frame-set stages in use (they see all of a frame set at once: a webcam's face tracking).
  void draw_frameset_stages() {
    const auto frameset = steps_in("frameset");
    if (frameset.empty()) return;
    std::string names;
    for (const auto& st : frameset) names += (names.empty() ? "" : ", ") + st.id;
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::vec(col::kTextDim), "Whole frame");
    ImGui::SameLine(0, 16);
    ImGui::TextUnformatted(names.c_str());
    if (ImGui::IsItemHovered()) ui::tooltip("Stages that work on whole frames before the eye stages (set by the profile).");
  }

  /// Which analysis steps run (only while idle).
  /// What the interface draws for an eye, read from the frame's sample through the core outputs'
  /// types (PLUGINS-SPEC 3.10): each output is empty when no component in use provides it. Points into
  /// the sample: keep its SampleRef while using this.
  struct EyeOutputs {
    bool tracked = false;
    int camera = -1;
    const oi::ViewInfo* view = nullptr;
    oi::Output<oi::out::PupilCenter> pupil;
    oi::Output<oi::out::PupilSize> size;
    oi::Output<oi::out::PupilContour> contour;
    oi::Output<oi::out::Glints> glints;
    oi::Output<oi::out::IrisCenter> iris;
    oi::Output<oi::out::IrisEllipse> iris_ellipse;
    oi::Output<oi::out::EyelidsOutline> outline;
    /// The view is a quadrilateral a stage gave (a webcam's eye region): its image is resampled.
    [[nodiscard]] bool resampled() const { return view && view->corners.set; }
  };

  static EyeOutputs eye_outputs(const oi::SampleBlock& s, oi::Eye eye) { return view_outputs(s, eye, s.layout().view_of(eye)); }
  /// The same for one view (the sample's view `v`, if it is one of `eye`'s).
  static EyeOutputs view_outputs(const oi::SampleBlock& s, oi::Eye eye, int v) {
    EyeOutputs o;
    if (v < 0 || v >= s.layout().view_count() || s.layout().view_eye(v) != eye) return o;
    o.view = &s.info.views[static_cast<std::size_t>(v)];
    o.tracked = o.view->tracked;
    o.camera = o.view->camera;
    o.pupil = s.read<oi::out::PupilCenter>(v);
    o.size = s.read<oi::out::PupilSize>(v);
    o.contour = s.read<oi::out::PupilContour>(v);
    o.glints = s.read<oi::out::Glints>(v);
    o.iris = s.read<oi::out::IrisCenter>(v);
    o.iris_ellipse = s.read<oi::out::IrisEllipse>(v);
    o.outline = s.read<oi::out::EyelidsOutline>(v);
    return o;
  }

  /// A view's quadrilateral as a rotated square (exact when it is one), for drawing.
  static oi::RotatedSquare view_square(const oi::Corners& c) {
    return {(c.x(0) + c.x(1) + c.x(2) + c.x(3)) / 4, (c.y(0) + c.y(1) + c.y(2) + c.y(3)) / 4,
            std::hypot(c.x(1) - c.x(0), c.y(1) - c.y(0)), std::atan2(c.y(1) - c.y(0), c.x(1) - c.x(0))};
  }

  /// An eye image a stage resampled from the camera image (a rotated square, EyeView), drawn as a
  /// textured quad, with the steps' marks over it, through the square (UI-SPEC 8.2).
  void draw_resampled_eye(ImDrawList* dl, const Texture& tex, const oi::Frame& f, const EyeOutputs& er, ImVec2 box0,
                          ImVec2 box, const oi::SampleBlock& sample, int view) {
    const int px = er.view->display_pixels > 0 ? er.view->display_pixels : 128;
    const oi::RotatedSquare sq = view_square(er.view->corners);
    const oi::Rect& roi = f.info().roi;
    const float side = std::min(box.x, box.y);
    const ImVec2 q0(box0.x + (box.x - side) * 0.5f, box0.y + (box.y - side) * 0.5f);
    // Corners of the square: the outer edges of the resampled pixels.
    const float lo = -0.5f;
    const float hi = static_cast<float>(px) - 0.5f;
    auto uv = [&](float u, float v) {
      const oi::Point2 p = sq.to_image({u, v}, px);
      return ImVec2(static_cast<float>((p.x - roi.x + 0.5) / f.width()), static_cast<float>((p.y - roi.y + 0.5) / f.height()));
    };
    dl->AddRectFilled(q0, ImVec2(q0.x + side, q0.y + side), col::kField, 8);
    dl->AddImageQuad(tex.im(), q0, ImVec2(q0.x + side, q0.y), ImVec2(q0.x + side, q0.y + side), ImVec2(q0.x, q0.y + side),
                     uv(lo, lo), uv(hi, lo), uv(hi, hi), uv(lo, hi));
    // Image coordinates to screen: invert the square's affine map.
    const auto m = sq.transform(px);
    const double det = m[0] * m[4] - m[1] * m[3];
    if (std::abs(det) < 1e-12) return;
    const float scale = side / static_cast<float>(px);
    auto to_screen = [&](double x, double y) {
      const double dx = x - m[2];
      const double dy = y - m[5];
      const double u = (m[4] * dx - m[1] * dy) / det;
      const double v = (-m[3] * dx + m[0] * dy) / det;
      return ImVec2(q0.x + static_cast<float>((u + 0.5) * scale), q0.y + static_cast<float>((v + 0.5) * scale));
    };
    ImageMap map;
    map.to_screen = to_screen;
    map.scale = static_cast<float>(side / sq.size);
    map.rotation = static_cast<float>(-sq.angle);  // the square is drawn upright
    map.corner = q0;
    dl->PushClipRect(q0, ImVec2(q0.x + side, q0.y + side), true);  // on the image only
    draw_step_overlays(dl, map, sample, view);
    dl->PopClipRect();
  }

  void copy_subject_parameters(oi::Eye from, oi::Eye to) {
    int n = 0;
    std::vector<std::pair<std::string, oi::Value>> values;  // one change: a range's ends together
    for (const auto& path : adjust_parameters()) {
      // Camera by camera: each of the eye's views to the other eye's view of the same rank.
      for (int rank = 0; rank < oi::kMaxViews; ++rank) {
        const std::string src = path + oi::Settings::view_suffix(oi::index(from), rank);
        const std::string dst = path + oi::Settings::view_suffix(oi::index(to), rank);
        if (client_->settings()->index_of(src) < 0 || client_->settings()->index_of(dst) < 0) {
          if (rank == 0) continue;
          break;
        }
        values.emplace_back(dst, value_of(src));
        ++n;
      }
    }
    client_->set_together(values, [this](const oi::Client::Reply& r) {
      if (!r.ok) notify(r.error, true);
    });
    notify(std::to_string(n) + " parameters copied to the " + (to == oi::Eye::Left ? "left eye." : "right eye."));
  }
  /// An eye's first camera's subject parameters to its other cameras.
  void copy_to_views(oi::Eye eye, std::size_t views) {
    int n = 0;
    for (const auto& path : adjust_parameters()) {
      const std::string src = path + eye_suffix(eye);
      if (client_->settings()->index_of(src) < 0) continue;
      for (std::size_t rank = 1; rank < views; ++rank) {
        const std::string dst = path + oi::Settings::view_suffix(oi::index(eye), static_cast<int>(rank));
        if (client_->settings()->index_of(dst) < 0) continue;
        set_setting(dst, value_of(src));
        ++n;
      }
    }
    notify(std::to_string(n) + " parameters copied to the " + oi::to_string(eye) + " eye's other cameras.");
  }

  /// The setting --preview names, on an eye: a setting's path, or the first subject setting in use
  /// whose preview is that shorthand.
  ShownPreview forced_preview(oi::Eye eye) {
    const auto settings = client_->settings();
    if (settings->index_of(forced_preview_ + eye_suffix(eye)) >= 0) return {oi::index(eye), forced_preview_ + eye_suffix(eye)};
    oi::Preview wanted;
    try {
      wanted = oi::Preview(forced_preview_);
    } catch (const std::invalid_argument&) {
      return {};
    }
    const auto snap = settings->snapshot();
    for (const auto& base : adjust_parameters()) {
      const int idx = settings->index_of(base + eye_suffix(eye));
      if (!in_use(base) || idx < 0 || idx >= snap->size()) continue;
      if (snap->desc(idx).preview == wanted.resolved(base)) return {oi::index(eye), base + eye_suffix(eye)};
    }
    return {};
  }

  /// Draws what the parameter in use does, on the eye image (UI-SPEC 5.3), from the preview its
  /// setting declares (UI-SPEC 8.2): a tint of the pixels a gray level selects, a circle, or the
  /// two circles of a range.
  /// `path`: the setting whose preview it is.
  void draw_preview(ImDrawList* dl, const oi::Frame& f, const oi::Rect& r, ImVec2 p0, float scale, oi::Eye eye, int view,
                    int rank, const oi::SampleRef& sample, const std::string& path) {
    const auto settings = client_->settings();
    const auto snap = settings->snapshot();
    const int idx = settings->index_of(path);
    if (idx < 0 || idx >= snap->size()) return;
    const oi::ParamDesc& d = snap->desc(idx);
    const oi::Preview& pv = d.preview;
    using Kind = oi::Preview::Kind;
    using Test = oi::Preview::Test;
    // A value it draws: the setting itself, or another (this eye's, if per eye).
    auto value = [&](const std::string& setting) {
      if (setting.empty()) return number(d.path);
      // This view's own, else the eye's, else the setting itself.
      const std::string mine = setting + oi::Settings::view_suffix(oi::index(eye), rank);
      const std::string eyes = setting + eye_suffix(eye);
      return number(settings->index_of(mine) >= 0 ? mine : settings->index_of(eyes) >= 0 ? eyes : setting);
    };
    const ImU32 color = IM_COL32((pv.color >> 24) & 0xFF, (pv.color >> 16) & 0xFF, (pv.color >> 8) & 0xFF, pv.color & 0xFF);
    if (pv.kind == Kind::Tint) {
      // Tint the pixels the gray level selects, on the image smoothed as the step smooths it.
      const double level = value(pv.level);
      const double width = pv.test == Test::Band ? value(pv.width) : 0;
      const double blur = pv.blur.empty() ? 0 : value(pv.blur);
      const bool smooth = blur >= 1;
      if (smooth) tint_smoothed_.compute(oi::EyeImage{&f, eye, r, {}}, r, static_cast<int>(blur));
      // One texture per tint on a view: the frame is drawn after, so two tints can't share one.
      Texture& t = tints_[static_cast<std::size_t>(std::clamp(view, 0, oi::kMaxViews - 1)) * kTintsPerView + static_cast<std::size_t>(tint_slot_)];
      t.rgba.assign(static_cast<std::size_t>(r.width) * static_cast<std::size_t>(r.height) * 4, 0);
      const oi::Rect& roi = f.info().roi;
      const ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
      for (int y = 0; y < r.height; ++y) {
        const std::uint8_t* src = f.row(r.y - roi.y + y) + (r.x - roi.x);
        std::uint8_t* dst = t.rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(r.width) * 4;
        for (int x = 0; x < r.width; ++x) {
          const double v = smooth ? tint_smoothed_.at(r.x + x, r.y + y) : src[x];
          const bool on = pv.test == Test::Below ? v < level : pv.test == Test::Above ? v >= level : std::abs(v - level) <= width;
          if (!on) continue;
          dst[4 * x] = static_cast<std::uint8_t>(c.x * 255);
          dst[4 * x + 1] = static_cast<std::uint8_t>(c.y * 255);
          dst[4 * x + 2] = static_cast<std::uint8_t>(c.z * 255);
          dst[4 * x + 3] = static_cast<std::uint8_t>(c.w * 255);
        }
      }
      t.upload(r.width, r.height);
      dl->AddImage(t.im(), p0, ImVec2(p0.x + static_cast<float>(r.width) * scale, p0.y + static_cast<float>(r.height) * scale));
      return;
    }
    if (pv.kind == Kind::Zoom) {
      draw_zoom(dl, f, r, p0, scale, eye, view, sample, pv, color, value);
      return;
    }
    if (pv.kind != Kind::Circle && pv.kind != Kind::Range) return;
    // Circles: around the point output it names (the pupil), and none while it isn't measured (a
    // circle around a place means nothing elsewhere); around the image's center when it names none.
    ImVec2 c(p0.x + static_cast<float>(r.width) * scale * 0.5f, p0.y + static_cast<float>(r.height) * scale * 0.5f);
    if (pv.center == oi::kGlintSearchCenter) {
      // A glint search's radius: round each light's place when the search is by the model, else round the rough pupil (oi::GlintPlacesOnImage), in the globe's scale.
      oi::GlintPlaces places;
      if (!sample || pv.kind != Kind::Circle || !glint_places_of(*sample, view, "oi/eye/model", places) || !(places.mm_per_px > 0)) return;
      const double radius = value(pv.circle.setting) / places.mm_per_px;
      const std::string mode_path = d.path.substr(0, d.path.rfind("search_radius")) + "search";
      const oi::Value mode = value_of(mode_path);
      const bool by_model = std::holds_alternative<std::string>(mode) && std::get<std::string>(mode) == "model";
      std::vector<oi::Point> centers;
      if (by_model) {
        for (int k = 0; k < places.lights.lights; ++k) centers.push_back(places.lights.at[static_cast<std::size_t>(k)]);
      }
      if (centers.empty()) centers.push_back(places.pupil);
      for (const oi::Point& at : centers) {
        if (std::isnan(at.x) || std::isnan(at.y) || !(radius > 0)) continue;
        const ImVec2 cc(p0.x + static_cast<float>((at.x - r.x + 0.5) * scale), p0.y + static_cast<float>((at.y - r.y + 0.5) * scale));
        dl->AddCircle(cc, static_cast<float>(radius * scale), color, 0, 2.0f);
        dl->AddLine(ImVec2(cc.x - 7, cc.y), ImVec2(cc.x + 7, cc.y), color, 1.5f);  // the place the ring is round
        dl->AddLine(ImVec2(cc.x, cc.y - 7), ImVec2(cc.x, cc.y + 7), color, 1.5f);
        if (!pv.label.empty()) {  // numbered by the light when there are several
          const std::string text = pv.label + (by_model && centers.size() > 1 ? "." + std::to_string(&at - centers.data() + 1) : "");
          dl->AddText(ImVec2(cc.x + 9, cc.y - 18), color, text.c_str());
        }
      }
      return;
    }
    if (!pv.center.empty()) {
      const auto pc = sample ? oi::read_point_of_view(*sample, pv.center, view) : std::nullopt;
      if (!pc) return;
      c = ImVec2(p0.x + static_cast<float>((pc->x - r.x + 0.5) * scale), p0.y + static_cast<float>((pc->y - r.y + 0.5) * scale));
    }
    // A size in millimeters at the eye (a search radius) is drawn in pixels at the scale the step itself uses.
    double mm_per_px = 0.0;
    if (sample && d.units == "mm" && view >= 0 && view < static_cast<int>(sample->info.views.size())) {
      // The globe's scale, as the step itself uses it, so the ring is the size of the search; the rig's where no globe is in view.
      oi::GlintPlaces places;
      if (glint_places_of(*sample, view, "oi/eye/model", places) && places.mm_per_px > 0) {
        mm_per_px = places.mm_per_px;
      } else if (const auto rig = snap->rig_ptr(); rig) {
        mm_per_px = oi::eye_view(rig->camera(sample->info.views[static_cast<std::size_t>(view)].camera), oi::index(eye)).mm_per_px;
      }
    }
    auto circle = [&](const oi::Preview::Circle& k, ImU32 col, float thickness) {
      double v = value(k.setting);  // a range's other end is a setting of the same unit
      if (d.units == "mm") {
        if (!(mm_per_px > 0)) return;
        v /= mm_per_px;
      }
      const double radius = k.size == oi::Preview::Size::Area       ? std::sqrt(v / oi::kPi)
                            : k.size == oi::Preview::Size::Diameter ? v * 0.5
                                                                    : v;
      if (radius > 0) dl->AddCircle(c, static_cast<float>(radius * scale), col, 0, thickness);
    };
    if (pv.kind == Kind::Circle) {
      circle(pv.circle, color, 2.0f);
      if (!pv.center.empty()) {  // a search round a predicted place (P4's): the place too
        dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), color, 1.5f);
        dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), color, 1.5f);
        if (!pv.label.empty()) dl->AddText(ImVec2(c.x + 9, c.y - 18), color, pv.label.c_str());
      }
      return;
    }
    // A range: the end in use bold, the other faint.
    const ImU32 faint = (color & ~IM_COL32_A_MASK) | (((color >> IM_COL32_A_SHIFT) & 0xFF) * 110 / 255) << IM_COL32_A_SHIFT;
    for (const oi::Preview::Circle* end : {&pv.min, &pv.max}) {
      const bool mine = end->setting.empty();
      circle(*end, mine ? color : faint, mine ? 2.5f : 1.2f);
    }
  }

  /// A zoom preview (UI-SPEC 8.2): the window of the image around the place the preview names (else its fallback's), magnified in the image's bottom right corner
  /// always, the pixels above the level the step gave for this frame tinted, on the image smoothed as the step smooths it. The level is read from the sample, not
  /// worked out here, so a level that follows the frame's brightness is drawn as the step used it.
  template <class Value>
  void draw_zoom(ImDrawList* dl, const oi::Frame& f, const oi::Rect& r, ImVec2 p0, float scale, oi::Eye eye, int view, const oi::SampleRef& sample,
                 const oi::Preview& pv, ImU32 color, const Value& value) {
    if (!sample || !(pv.window_mm > 0)) return;
    const double blur = pv.blur.empty() ? 0.0 : value(pv.blur);
    auto at = oi::read_point_of_view(*sample, pv.center, view);
    const bool found = at.has_value();
    if (!at && !pv.fallback.empty()) at = oi::read_point_of_view(*sample, pv.fallback, view);
    if (!at) return;
    // The window's half side in pixels: its size at the eye, at the rig's scale for this camera (as a circle in mm).
    double mm_per_px = 0.0;
    if (view >= 0 && view < static_cast<int>(sample->info.views.size())) {
      if (const auto rig = client_->settings()->snapshot()->rig_ptr(); rig) {
        mm_per_px = oi::eye_view(rig->camera(sample->info.views[static_cast<std::size_t>(view)].camera), oi::index(eye)).mm_per_px;
      }
    }
    if (!(mm_per_px > 0)) return;
    const int half = std::max(2, static_cast<int>(std::lround(pv.window_mm / mm_per_px)));
    const int side = 2 * half + 1;
    const oi::Rect win{static_cast<int>(std::lround(at->x)) - half, static_cast<int>(std::lround(at->y)) - half, side, side};
    double level = oi::kNaN;
    if (const auto out = oi::read_output_of_view(*sample, pv.level_output, view, false)) {
      const oi::FieldDef* nf = oi::find_field(*out->def, pv.level_field);
      if (nf && nf->type == oi::FieldType::Number) std::memcpy(&level, out->data + nf->offset, sizeof level);
    }
    // The pixels the step leaves out of its search, shaded: beyond the ellipse it gives (the pupil's) shrunk by its margin, and the disk around its point (P1's).
    oi::Ellipse keep;
    bool has_keep = false;
    if (!pv.keep_output.empty()) {
      if (const auto out = oi::read_output_of_view(*sample, pv.keep_output, view)) {
        for (const oi::FieldDef& fd : out->def->fields) {
          if (fd.type != oi::FieldType::Ellipse) continue;
          std::memcpy(&keep, out->data + fd.offset, sizeof keep);
          has_keep = std::isfinite(keep.center.x) && std::isfinite(keep.center.y) && std::isfinite(keep.major) && std::isfinite(keep.minor);
          break;
        }
      }
    }
    const double shrink = pv.keep_shrink.empty() ? 0.0 : value(pv.keep_shrink);
    const double keep_a = 0.5 * keep.major - shrink, keep_b = 0.5 * keep.minor - shrink;
    const double keep_c = std::cos((std::isfinite(keep.angle) ? keep.angle : 0.0) * oi::kRadPerDeg), keep_s = std::sin((std::isfinite(keep.angle) ? keep.angle : 0.0) * oi::kRadPerDeg);
    const std::optional<oi::Point> drop = pv.drop_center.empty() ? std::nullopt : oi::read_point_of_view(*sample, pv.drop_center, view);
    const double drop_radius = pv.drop_radius.empty() ? 0.0 : value(pv.drop_radius);
    auto left_out = [&](int ix, int iy) {
      if (drop && (ix - drop->x) * (ix - drop->x) + (iy - drop->y) * (iy - drop->y) <= drop_radius * drop_radius) return true;
      if (!has_keep) return false;
      const double dx = ix - keep.center.x, dy = iy - keep.center.y;
      const double u = dx * keep_c + dy * keep_s, w = -dx * keep_s + dy * keep_c;
      return !(keep_a > 0 && keep_b > 0) || (u * u) / (keep_a * keep_a) + (w * w) / (keep_b * keep_b) > 1.0;
    };
    const bool smooth = blur >= 1;
    if (smooth) tint_smoothed_.compute(oi::EyeImage{&f, eye, r, {}}, win, static_cast<int>(blur));
    // The window as a texture, one pixel a pixel (drawn magnified, nearest): the image's gray, the tint blended over the pixels above the level; black outside the picture.
    Texture& t = tints_[static_cast<std::size_t>(std::clamp(view, 0, oi::kMaxViews - 1)) * kTintsPerView + static_cast<std::size_t>(tint_slot_)];
    t.rgba.assign(static_cast<std::size_t>(side) * static_cast<std::size_t>(side) * 4, 0);
    const oi::Rect& roi = f.info().roi;
    const ImVec4 c = ImGui::ColorConvertU32ToFloat4(color);
    for (int y = 0; y < side; ++y) {
      for (int x = 0; x < side; ++x) {
        std::uint8_t* px = t.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(side) + static_cast<std::size_t>(x)) * 4;
        px[3] = 255;
        const int ix = win.x + x, iy = win.y + y;
        if (!r.contains(ix, iy)) continue;
        const double raw = f.row(iy - roi.y)[ix - roi.x];
        const double v = smooth ? tint_smoothed_.at(ix, iy) : raw;
        const double a = v > level ? c.w : 0.0;  // not above a NaN level: no tint
        double red = raw * (1 - a) + c.x * 255 * a;
        double green = raw * (1 - a) + c.y * 255 * a;
        double blue = raw * (1 - a) + c.z * 255 * a;
        if (left_out(ix, iy)) {  // a blue veil over what the search doesn't look at
          constexpr double kVeil = 0.55;
          red = red * (1 - kVeil) + 76 * kVeil;
          green = green * (1 - kVeil) + 141 * kVeil;
          blue = blue * (1 - kVeil) + 255 * kVeil;
        }
        px[0] = static_cast<std::uint8_t>(red);
        px[1] = static_cast<std::uint8_t>(green);
        px[2] = static_cast<std::uint8_t>(blue);
      }
    }
    t.upload(side, side);
    // Where the window is on the image, and where it is magnified: always the bottom right corner, so it does not move about.
    const ImVec2 w0(p0.x + static_cast<float>(win.x - r.x) * scale, p0.y + static_cast<float>(win.y - r.y) * scale);
    const ImVec2 w1(w0.x + static_cast<float>(side) * scale, w0.y + static_cast<float>(side) * scale);
    dl->AddRect(w0, w1, color | IM_COL32_A_MASK, 0, 0, 1.0f);
    const float img_w = static_cast<float>(r.width) * scale, img_h = static_cast<float>(r.height) * scale;
    const float size = 0.3f * std::min(img_w, img_h);
    const float margin = 10.0f;
    const float scale_row = 34.0f;  // the scale bar and the nose's N are in the bottom corners: the zoom is above them
    const ImVec2 q0(p0.x + img_w - margin - size, p0.y + img_h - scale_row - size);
    const ImVec2 q1(q0.x + size, q0.y + size);
    dl->AddImage(t.im(), q0, q1);
    dl->AddRect(q0, q1, color | IM_COL32_A_MASK, 0, 0, 1.5f);
    // Where it was found: the cross the image has for it, at its place in the window (pixel centers at +0.5).
    if (found && pv.mark != 0) {
      const float k = size / static_cast<float>(side);
      const ImVec2 c(q0.x + (static_cast<float>(at->x) - static_cast<float>(win.x) + 0.5f) * k, q0.y + (static_cast<float>(at->y) - static_cast<float>(win.y) + 0.5f) * k);
      const ImU32 mark = IM_COL32((pv.mark >> 24) & 0xFF, (pv.mark >> 16) & 0xFF, (pv.mark >> 8) & 0xFF, pv.mark & 0xFF);
      dl->PushClipRect(q0, q1, true);
      dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), mark, 1.5f);
      dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), mark, 1.5f);
      dl->PopClipRect();
    }
  }

  // ---- The Cameras tab (UI-SPEC 5.2) ----

  void draw_cameras_view(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    const auto views = views_list();
    const auto mapping = first_views(views);
    const auto cams = cameras();
    const auto reports = camera_reports();
    ImGui::BeginChild("##cameras_scroll", ImVec2(0, 0), false);  // a window too short for the cards scrolls them
    // Every camera: its whole sensor, the frame where its ROI is, the eye regions on it. Up to
    // three in a row (six cameras: two rows).
    const std::size_t n = frames.size();
    const std::size_t per_row = std::max<std::size_t>(1, std::min<std::size_t>(n, 3));
    const std::size_t rows = (n + per_row - 1) / per_row;
    const float gap = 28;  // more than two grab margins, so neighbors don't overlap
    ImVec2 avail = ImGui::GetContentRegionAvail();
    avail.x -= ImGui::GetStyle().ScrollbarSize + ImGui::GetStyle().ItemSpacing.x * 2;  // the tab scrolls when the cards do not fit; a little room so the last card's slider buttons are not cut
    // What a camera's controls took under its image last frame (measured, as the rows wrap and stack with the width), and some room.
    const float controls_h = camera_controls_h_ > 0 ? camera_controls_h_ + 6 : ImGui::GetTextLineHeightWithSpacing() * 3 + 5 * ImGui::GetFrameHeightWithSpacing();
    float controls_used = 0, region_used = 0;
    const float area_top = ImGui::GetCursorScreenPos().y;
    const float cell_w = (avail.x - gap * static_cast<float>(per_row - 1)) / static_cast<float>(per_row);
    const float cell_h = std::max(120.0f, avail.y / static_cast<float>(std::max<std::size_t>(rows, 1)) - controls_h);
    if (textures_.size() < n) textures_.resize(n);
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // In the order the Eyes tab shows the eyes (the left eye's camera first, the right eye's next, the others after, each by its number),
    // so a view never swaps where an eye is when a camera is set to see the other one.
    std::vector<std::size_t> order(n);
    for (std::size_t c = 0; c < n; ++c) order[c] = c;
    {
      auto rank = [&](std::size_t c) {
        const oi::Value v = value_of(oi::camera_sees_path(static_cast<int>(c)));
        const std::string sees = std::holds_alternative<std::string>(v) ? std::get<std::string>(v) : std::string();
        return sees == "left eye" ? 0 : sees == "right eye" ? 1 : 2;
      };
      std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return rank(a) < rank(b); });
    }
    for (std::size_t pos = 0; pos < n; ++pos) {
      const std::size_t c = order[pos];
      if (!frames[c]) continue;
      const oi::Frame& f = *frames[c];
      textures_[c].update(f);
      const oi::Rect& roi = f.info().roi;
      // A recording that says where its frames sat on the sensor but not how big the sensor was: the frame is drawn alone (the
      // sensor is not known), and what is placed on it follows the frame's corner.
      const int cam_w = c < cams.size() ? cams[c].width : 0, cam_h = c < cams.size() ? cams[c].height : 0;
      const bool sensor_known = cam_w >= roi.x + roi.width && cam_h >= roi.y + roi.height;
      const int off_x = sensor_known ? 0 : roi.x, off_y = sensor_known ? 0 : roi.y;
      const int sensor_w = sensor_known ? cam_w : roi.width;
      const int sensor_h = sensor_known ? cam_h : roi.height;
      const oi::Rect sensor{0, 0, sensor_w, sensor_h};
      const auto roi_g = roi_group(static_cast<int>(c));  // the source's rectangle on this camera
      const bool has_roi = roi_g != nullptr;
      if (pos % per_row != 0) ImGui::SameLine(0, gap);
      else if (pos > 0) ImGui::Dummy(ImVec2(0, 8));
      ImGui::BeginGroup();
      ImGui::PushID(static_cast<int>(c));
      const float scale = std::min(cell_w / static_cast<float>(sensor_w), cell_h / static_cast<float>(sensor_h));
      const ImVec2 sz(static_cast<float>(sensor_w) * scale, static_cast<float>(sensor_h) * scale);
      const ImVec2 cell0 = ImGui::GetCursorScreenPos();
      const ImVec2 p0(cell0.x + (cell_w - sz.x) * 0.5f, cell0.y);
      // The clickable area reaches a little past the image, so corner handles on its edge can be
      // grabbed anywhere on the handle, not just on the half inside the image.
      const float margin = 12.0f;
      ImGui::SetCursorScreenPos(ImVec2(p0.x - margin, p0.y - margin));
      ImGui::InvisibleButton("##frame", ImVec2(sz.x + 2 * margin, sz.y + 2 * margin));
      const bool active = ImGui::IsItemActive();
      const bool activated = ImGui::IsItemActivated();
      const bool hovered = ImGui::IsItemHovered();
      ImDrawList* dl = ImGui::GetWindowDrawList();
      auto to_screen = [&](double x, double y) {
        return ImVec2(p0.x + static_cast<float>((x - off_x) * scale), p0.y + static_cast<float>((y - off_y) * scale));
      };
      // The sensor (dark where the camera doesn't send), then the frame at its ROI.
      dl->AddRectFilled(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), col::kField, 8);
      const ImVec2 q0 = to_screen(roi.x, roi.y);
      const ImVec2 q1 = to_screen(roi.x + roi.width, roi.y + roi.height);
      dl->AddImageRounded(textures_[c].im(), q0, q1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE,
                          roi.width == sensor_w && roi.height == sensor_h ? 8.0f : 2.0f);

      draw_scale_bar(dl, q0, q1, scale, -1, static_cast<int>(c), to_screen);
      auto handles = [&](ImVec2 a, ImVec2 b, ImU32 color, float thickness) {
        dl->AddRect(a, b, color, 3, 0, thickness);
        const ImVec2 corners[4] = {a, ImVec2(b.x, a.y), ImVec2(a.x, b.y), b};
        for (const auto& k : corners) dl->AddRectFilled(ImVec2(k.x - 5, k.y - 5), ImVec2(k.x + 5, k.y + 5), color, 2);
      };
      // Corners first (12 px around each), then inside.
      auto hit = [&](ImVec2 a, ImVec2 b) {
        const ImVec2 corners[4] = {a, ImVec2(b.x, a.y), ImVec2(a.x, b.y), b};
        for (int i = 0; i < 4; ++i) {
          if (std::abs(mouse.x - corners[i].x) <= 12 && std::abs(mouse.y - corners[i].y) <= 12) return i + 1;
        }
        return mouse.x > a.x && mouse.x < b.x && mouse.y > a.y && mouse.y < b.y ? 0 : -1;
      };
      // The eye's name: inside its region, or, when the region is small, just outside it (above, else below, else inside).
      auto eye_chip = [&](ImVec2 a, ImVec2 b, oi::Eye eye) {
        const ImVec2 cs = chip_size(eye_name(eye), eye_color(eye));
        const bool small = b.x - a.x < cs.x * 1.6f || b.y - a.y < cs.y * 3.0f;
        ImVec2 at(a.x + 8, a.y + 8);
        if (small) {
          at = ImVec2(a.x, a.y - cs.y - 3);
          if (at.y < p0.y) at.y = b.y + 3;
          if (at.y + cs.y > p0.y + sz.y) at = ImVec2(a.x + 8, a.y + 8);
        }
        chip(at, eye_name(eye), eye_color(eye));
      };
      int hover_mode = -1;
      // The camera ROI: an outline on the sensor. It's moved with the buttons below, not dragged:
      // what's outside it can't be seen (UI-SPEC 5.2).
      if (has_roi && (roi.width != sensor_w || roi.height != sensor_h)) {
        dl->AddRect(q0, q1, IM_COL32(255, 255, 255, 140), 2, 0, 1.0f);
      }
      // The whole frames, as the cameras give them: no step's marks here (the PI, 2026-11-17; the
      // Eyes view and the Monitor's thumbnails have them). Only where each eye's image comes from:
      // its region (below), or its square when a step cut it from a face camera (a webcam's eyes).
      if (sample) {
        dl->PushClipRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), true);
        for (int v = 0; v < sample->layout().view_count(); ++v) {
          const EyeOutputs er = view_outputs(*sample, sample->layout().view_eye(v), v);
          if (!er.tracked || er.camera != static_cast<int>(c) || !er.resampled()) continue;
          const oi::Corners& k = er.view->corners;
          ImVec2 pts[4];
          for (int i = 0; i < 4; ++i) pts[i] = to_screen(k.x(i), k.y(i));
          dl->AddPolyline(pts, 4, eye_color(sample->layout().view_eye(v)), ImDrawFlags_Closed, 2.0f);
        }
        dl->PopClipRect();
      }
      // The eye regions: drag to move, a corner to resize. An eye's region setting is its first
      // view's; its other views (more cameras on the eye) are outlined, the whole image they send.
      // A camera that sees the face has none: its eyes are found on every frame.
      const oi::Value sees_v = value_of(oi::camera_sees_path(static_cast<int>(c)));
      const std::string sees_name = std::holds_alternative<std::string>(sees_v) ? std::get<std::string>(sees_v) : std::string();
      const bool face_camera = sees_name == "face";
      for (const auto& m : views) {
        const oi::Eye eye = m.eye;
        const int e = oi::index(eye);
        if (m.both || m.camera != static_cast<int>(c) || face_camera) continue;
        const oi::Rect r = visible_region(f, m.region);
        const ImVec2 a = to_screen(r.x, r.y);
        const ImVec2 b = to_screen(r.x + r.width, r.y + r.height);
        const auto& first = mapping[static_cast<std::size_t>(e)];
        if (first.camera != m.camera) {
          dl->AddRect(a, b, eye_color(eye), 3, 0, 1.5f);
          eye_chip(a, b, eye);
          continue;
        }
        // A camera on one eye with no region set is the whole frame: nothing to drag (D579). Set region, under the camera, makes one.
        if (oi::sees_one_eye(sees_name) && !region_is_set(eye)) {
          chip(ImVec2(a.x + 8, a.y + 8), eye_name(eye), eye_color(eye));
          continue;
        }
        handles(a, b, eye_color(eye), drag_.eye == e ? 3.0f : 2.0f);
        eye_chip(a, b, eye);
        if (hovered && drag_.eye < 0 && hover_mode < 0) hover_mode = hit(a, b);
        if (activated && drag_.eye < 0) {
          const int mode = hit(a, b);
          if (mode >= 0) {
            make_custom(mapping, frames, static_cast<int>(c));
            drag_ = {};
            drag_.eye = e;
            drag_.mode = mode;
            drag_.mouse0 = mouse;
            drag_.rect0 = r;
            drag_.scale = scale;
            drag_.camera = static_cast<int>(c);
            drag_.bounds = roi;  // an eye region stays within what the camera sends
            drag_.prefix = std::string("eyes.") + oi::to_string(eye) + ".";
            begin_drag_edit();
          }
        }
      }
      if (active && drag_.eye >= 0 && drag_.camera == static_cast<int>(c)) update_drag();
      // The cursor says what a drag will do.
      const int mode = drag_.eye >= 0 && drag_.camera == static_cast<int>(c) ? drag_.mode : hover_mode;
      if (mode == 0) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
      if (mode == 1 || mode == 4) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
      if (mode == 2 || mode == 3) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);

      const float controls_top = p0.y + sz.y + 8;
      // Information and controls (UI-SPEC 5.2): a sentence, "Camera N sees [what] [how]", the frame's size, then one table.
      ImGui::SetCursorScreenPos(ImVec2(cell0.x, p0.y + sz.y + 8));
      const auto descs = client_->settings()->descriptors();
      const auto snap = client_->settings()->snapshot();
      std::vector<int> sentence, mounting, numbers;  // the settings the engine says go with the image (ParamDesc::with_image), by how they are drawn
      for (int i = 0; i < snap->size() && i < static_cast<int>(descs.size()); ++i) {
        const auto& d = descs[static_cast<std::size_t>(i)];
        if (!d.with_image || camera_of_setting(d.path) != static_cast<int>(c) || !in_use(d.path)) continue;
        if ((d.type == oi::ParamType::Bool && !d.words.empty()) || d.turns) sentence.push_back(i);
        else if (d.type == oi::ParamType::Double || d.type == oi::ParamType::Int) numbers.push_back(i);
        else mounting.push_back(i);
      }
      ImGui::AlignTextToFramePadding();
      ImGui::Text("Camera %zu", c);
      const std::optional<oi::CameraReport>& report = c < reports.size() ? reports[c] : std::nullopt;
      if (report && !report->device.empty() && ImGui::IsItemHovered()) {
        ui::tooltip("%s%s%s", report->device.c_str(), report->serial.empty() ? "" : ", serial ", report->serial.c_str());
      }
      ImGui::SameLine(0, 10);
      ImGui::TextColored(col::vec(col::kTextDim), "sees");
      ImGui::SameLine();
      {
        const std::string path = oi::camera_sees_path(static_cast<int>(c));
        const oi::Value v = value_of(path);
        const std::string sees = std::holds_alternative<std::string>(v) ? std::get<std::string>(v) : std::string();
        ImGui::SetNextItemWidth(ImGui::CalcTextSize("both eyes").x + ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x);
        if (ImGui::BeginCombo("##sees", sees.c_str())) {
          const auto engine = client_->query("engine.describe");
          for (const auto& v : engine->at("camera_views")) {
            const std::string view = v.get<std::string>();
            if (ImGui::Selectable(view.c_str(), view == sees)) set_setting(path, view);
          }
          ImGui::EndCombo();
        }
        if (ImGui::IsItemHovered()) {
          ui::tooltip("What this camera sees. Eyes are tracked; other views (scene, retina…) are recorded. Plugins can "
                      "add views.");
        }
      }
      // How, in the declaration's words (a Bool's `words`): "directly", "through a mirror".
      // The rest of the sentence, in the declarations' words ("directly", "with up pointing [arrow]"): on the next line
      // when it doesn't fit.
      for (const int i : sentence) {
        const auto& d = descs[static_cast<std::size_t>(i)];
        const float lead_w = d.lead.empty() ? 0.0f : ImGui::CalcTextSize(d.lead.c_str()).x + 6;
        const float arrow_w = ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x;  // the drop-down's arrow and padding
        const float control_w = d.turns ? 96.0f : ImGui::CalcTextSize(d.words[0].size() > d.words[1].size() ? d.words[0].c_str() : d.words[1].c_str()).x + arrow_w;
        if (ImGui::GetItemRectMax().x + 6 + lead_w + control_w <= cell0.x + cell_w) ImGui::SameLine(0, 6);
        ImGui::AlignTextToFramePadding();
        if (!d.lead.empty()) {
          ImGui::TextColored(col::vec(col::kTextDim), "%s", d.lead.c_str());
          ImGui::SameLine(0, 6);
        }
        if (d.turns) {
          std::vector<int> degrees;
          int at = 0;
          const std::string cur = std::holds_alternative<std::string>(snap->value(i)) ? std::get<std::string>(snap->value(i)) : std::string("0");
          for (std::size_t k = 0; k < d.choices.size(); ++k) {
            degrees.push_back(std::atoi(d.choices[k].c_str()));
            if (d.choices[k] == cur) at = static_cast<int>(k);
          }
          ImGui::PushID(d.path.c_str());
          if (ui::turns_combo("turns", degrees.data(), static_cast<int>(degrees.size()), &at, control_w)) set_setting(d.path, d.choices[static_cast<std::size_t>(at)]);
          ImGui::PopID();
        } else {
          draw_words_combo(d, snap->value(i), control_w);
        }
      }
      // The frame's size and rate, and a Teledyne camera's input line: in the ROI's row when it has one, else a line of their own.
      auto frame_info = [&](bool own_line) {
        char text[96];
        std::snprintf(text, sizeof text, "%d × %d of %d × %d · %.0f Hz", roi.width, roi.height, sensor_w, sensor_h, c < cams.size() ? cams[c].frame_rate : 0.0);
        const float need = ImGui::CalcTextSize(text).x + 8;
        const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;  // the cell's right edge
        if (!own_line && ImGui::GetItemRectMax().x + 10 + need <= right) ImGui::SameLine(0, 10);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(col::vec(col::kTextDim), "%s", text);
        if (f.info().lines >= 0) {
          // The camera's input lines at the end of exposure (Teledyne cameras): to check a sync input.
          const bool high = (f.info().lines & 1) != 0;
          ImGui::SameLine(0, 14);
          ui::dot_text(high ? col::kGood : col::kTextFaint, "line 0 %s", high ? "high" : "low");
          if (ImGui::IsItemHovered()) {
            ui::tooltip("Input line 0 (black wire) at the end of this frame's exposure: free for a sync signal from a "
                        "stimulus computer. Recorded in the frames file (lines column). Wiring: docs/hardware.md.");
          }
        }
      };
      // Where the camera cut what was asked (the exposure by the frame rate, a window by the sensor): what it says.
      if (report && !report->note.empty()) ui::caption("%s", report->note.c_str());
      const oi::Value turn = value_of(oi::camera_rig_prefix(static_cast<int>(c)) + "rotation");
      const bool turned = std::holds_alternative<std::string>(turn) && std::get<std::string>(turn) != "0";
      const bool info_in_roi_row = has_roi && !turned;
      if (!info_in_roi_row) frame_info(true);
      // One table, one column of labels for every row, so the controls line up.
      if ((!mounting.empty() || !numbers.empty() || has_roi) &&
          ImGui::BeginTable("##camctl", 2, ImGuiTableFlags_SizingStretchProp, ImVec2(cell_w, 0))) {
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthFixed, ImGui::GetFontSize() * 7.5f);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch);
        for (const int i : mounting) {  // how it is mounted (the rotation) first
          const auto& d = descs[static_cast<std::size_t>(i)];
          draw_setting_row(d, snap->value(i), humanize(d.path.substr(d.path.rfind('.') + 1)));
        }
        if (has_roi && turned) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::TableNextColumn();
          ImGui::PushTextWrapPos(0);
          ui::caption("The ROI is the camera's own, in its sensor's axes: with the images rotated it can't be moved here: set the rotation to 0 to move it.");
          ImGui::PopTextWrapPos();
        } else if (has_roi) {
          draw_roi_controls(static_cast<int>(c), *roi_g, roi, sensor, [&] { frame_info(false); });
        }
        // The numbers (gain, exposure), two to a row, each with its units in it: the gain first and wider, the exposure is rarely changed.
        std::stable_sort(numbers.begin(), numbers.end(), [&](int a, int b) {
          return (descs[static_cast<std::size_t>(a)].standard == "camera.gain") > (descs[static_cast<std::size_t>(b)].standard == "camera.gain");
        });
        // Two sliders with their − + and reset need room: one to a row when the column is too narrow.
        const float value_w = cell_w - ImGui::GetFontSize() * 7.5f - 2 * ImGui::GetStyle().CellPadding.x;
        const float two_need = (30.0f + 2 * (ImGui::GetFrameHeight() + 2) + ui::reset_button_width() + 16) / 0.4f;  // the narrower slider gets 40 %
        const std::size_t per_row = value_w >= two_need ? 2 : 1;
        for (std::size_t k = 0; k < numbers.size(); k += per_row) {
          const std::size_t n_in_row = std::min<std::size_t>(per_row, numbers.size() - k);
          std::string label;
          for (std::size_t j = 0; j < n_in_row; ++j) {
            const auto& d = descs[static_cast<std::size_t>(numbers[k + j])];
            label += (label.empty() ? "" : ", ") + humanize(d.path.substr(d.path.rfind('.') + 1));
          }
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::AlignTextToFramePadding();
          ImGui::TextColored(col::vec(col::kTextDim), "%s", label.c_str());
          ImGui::TableNextColumn();
          if (ImGui::BeginTable("##pair", static_cast<int>(n_in_row), ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("a", ImGuiTableColumnFlags_WidthStretch, 0.6f);
            if (n_in_row > 1) ImGui::TableSetupColumn("b", ImGuiTableColumnFlags_WidthStretch, 0.4f);
            for (std::size_t j = 0; j < n_in_row; ++j) {
              const int i = numbers[k + j];
              const auto& d = descs[static_cast<std::size_t>(i)];
              ImGui::TableNextColumn();
              const oi::Value reset = reset_value(d);
              draw_setting_control(d, snap->value(i), setting_locked(d), !(snap->value(i) == reset), reset);
            }
            ImGui::EndTable();
          }
          if (report) {
            for (std::size_t j = 0; j < n_in_row; ++j) {
              const int i = numbers[k + j];
              draw_applied_beside(descs[static_cast<std::size_t>(i)], snap->value(i), *report);
            }
          }
        }
        ImGui::EndTable();
      }
      // Last: where the eye is looked for, which leaves the recorded video as it is.
      const float natural_y = ImGui::GetCursorScreenPos().y;  // where the controls end, the region (if any) not counted
      float region_this = 0;
      if (!face_camera) {
        // Pinned to the bottom of the camera's row when there is room (its height as it was drawn last frame).
        const float row_bottom = area_top + avail.y * static_cast<float>(c / per_row + 1) / static_cast<float>(std::max<std::size_t>(rows, 1)) - (rows > 1 ? 8.0f : 0.0f);
        const float want = row_bottom - camera_region_h_;
        if (camera_region_h_ > 0 && want > ImGui::GetCursorScreenPos().y) ImGui::SetCursorScreenPos(ImVec2(cell0.x, want));
        const float before = ImGui::GetCursorScreenPos().y;
        draw_region_controls(static_cast<int>(c), sees_name, views, roi);
        region_this = ImGui::GetCursorScreenPos().y - before;
        region_used = std::max(region_used, region_this);
      }
      if (mounting.empty() && numbers.empty() && !has_roi) ui::caption("%s", fs::path(c < cams.size() ? cams[c].name : "").filename().string().c_str());
      controls_used = std::max(controls_used, natural_y - controls_top + region_this);
      ImGui::PopID();
      ImGui::EndGroup();
    }
    camera_controls_h_ = controls_used;
    camera_region_h_ = region_used;
    if (drag_.eye >= 0 && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      client_->end_edit(drag_.prefix.substr(0, drag_.prefix.size() - 1));  // the region's group: all four
      drag_ = {};
    }
    ImGui::EndChild();
  }

  /// The camera a setting belongs to: "rig.camera<N>.…" or "<a source's address>camera<N>.…" give N; -1 for any other.
  static int camera_of_setting(const std::string& path) {
    // The part that is "camera" and a number: a source's address has the family `cameras` before it (source.cameras.webcam.camera0.device).
    for (std::size_t at = path.find(".camera"); at != std::string::npos; at = path.find(".camera", at + 1)) {
      std::size_t k = at + 7, e = k;
      while (e < path.size() && std::isdigit(static_cast<unsigned char>(path[e]))) ++e;
      if (e > k && e < path.size() && path[e] == '.') return std::stoi(path.substr(k, e - k));
    }
    return -1;
  }

  /// Under the row of a camera's exposure or gain (the source's setting, what was requested): what the camera
  /// applied, when it isn't that (PLUGINS-SPEC 8.15). Nothing where the camera can't say or applied what was asked.
  void draw_applied_beside(const oi::ParamDesc& d, const oi::Value& requested, const oi::CameraReport& report) {
    const bool exposure = d.standard == "camera.exposure";  // the standards, D538: any source's
    const bool gain = d.standard == "camera.gain";
    const double* asked = std::get_if<double>(&requested);
    if (!(exposure || gain) || !asked) return;
    const double applied = exposure ? report.exposure_ms : report.gain_db;
    if (!(exposure ? oi::exposure_differs(*asked, applied) : oi::gain_differs(*asked, applied))) return;
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::TableNextColumn();
    ImGui::TextColored(col::vec(col::kTextDim), "applied %.3g %s", applied, exposure ? "ms" : "dB");
    if (ImGui::IsItemHovered()) {
      ui::tooltip("What the camera used, which isn't what was requested above%s%s.", report.note.empty() ? "" : ": ", report.note.c_str());
    }
  }

  /// The current source's hardware ROI on a camera: the rectangle group it declares on it.
  std::shared_ptr<const oi::GroupDesc> roi_group(int camera) {
    const std::string own = source_prefix();
    for (const auto& d : client_->settings()->descriptors()) {
      if (d.group && d.group->kind == oi::GroupKind::Rectangle && d.group->camera == camera && d.group->path.rfind(own, 0) == 0) {
        return d.group;
      }
    }
    return nullptr;
  }

  /// Center eyes has something to do only for a camera whose ROI is smaller than its sensor: on a full frame it is left out.
  template <class Cams>
  bool any_roi_smaller(const std::vector<oi::FrameRef>& frames, const Cams& cams) {
    bool any_roi = false;
    for (std::size_t c = 0; c < frames.size(); ++c) {
      if (frames[c] && roi_group(static_cast<int>(c)) != nullptr) {
        const oi::Rect& r = frames[c]->info().roi;
        const int sw = c < cams.size() && cams[c].width > 0 ? cams[c].width : r.x + r.width;
        const int sh = c < cams.size() && cams[c].height > 0 ? cams[c].height : r.y + r.height;
        any_roi = any_roi || r.width < sw || r.height < sh;
      }
    }
    return any_roi;
  }

  /// The Cameras tab's action, on the tabs' row: one Center eyes for every camera (UI-SPEC 5.2).
  void draw_cameras_action() {
    {
      if (ui::icon_button("center_eyes", Icon::Eye, "Center eyes", Tone::Primary, can("camera.center_roi"))) center_eyes();
      if (ImGui::IsItemHovered()) {
        ui::tooltip("Move every camera's ROI so its eye is in its middle. A camera looks at its whole sensor for a moment to "
                    "find the eye, if it can. One that shows no single eye, or whose ROI can't move, is left out.");
      }
    }
  }

  /// Center eyes: every camera's ROI on its eye, and where each eye was found (the picture it was found in, and the gray level the pupil was
  /// read at); the cameras that could not be centered, named with why (the others are centered all the same).
  void center_eyes() {
    try {
      const oi::Json r = client_->call("camera.center_roi", oi::Json::object());
      std::string found, failed;
      for (const auto& one : r.at("cameras")) {
        const std::string camera = "camera " + std::to_string(one.value("camera", 0));
        if (one.contains("error")) {
          failed += (failed.empty() ? "" : "; ") + camera + ": " + one.value("error", "");
        } else if (one.contains("from")) {
          std::string how = one.value("from", "");
          if (one.contains("level")) how += ", level " + std::to_string(static_cast<int>(std::lround(one.at("level").get<double>())));
          found += (found.empty() ? "" : "; ") + camera + " (" + how + ")";
        }
      }
      if (!found.empty()) notify("Centered " + found, false);
      if (!failed.empty()) notify("Not centered: " + failed, true);
    } catch (const std::exception& e) {
      notify(e.what(), true);
    }
  }

  /// A Bool that says its two values in words (ParamDesc::words) as a drop-down of them.
  bool draw_words_combo(const oi::ParamDesc& d, const oi::Value& v, float width) {
    const bool on = std::holds_alternative<bool>(v) && std::get<bool>(v);
    bool changed = false;
    ImGui::PushID(d.path.c_str());
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo("##words", d.words[on ? 1 : 0].c_str())) {
      for (int k = 0; k < 2; ++k) {
        if (ImGui::Selectable(d.words[static_cast<std::size_t>(k)].c_str(), (k == 1) == on) && (k == 1) != on) {
          set_setting(d.path, k == 1);
          changed = true;
        }
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ui::tooltip("%s", d.help.c_str());
    ImGui::PopID();
    return changed;
  }

  /// A camera's hardware ROI (UI-SPEC 5.2), one row of the camera's table: arrows that move it by a step. Its size is the rig's, not set here.
  void draw_roi_controls(int camera, const oi::GroupDesc& g, const oi::Rect& roi, const oi::Rect& sensor, const std::function<void()>& after) {
    // `roi` is where the frame is on the sensor as the pipeline sees it (flipped back when the camera is behind a mirror), and the arrows move it on
    // that picture; the setting is the camera's own, on the sensor as it sends it: the moved rectangle goes back through the mounting.
    const oi::Value mirror = value_of(oi::camera_rig_prefix(camera) + "mirror");
    const bool mirrored = std::holds_alternative<bool>(mirror) && std::get<bool>(mirror);
    auto move = [&](int dx, int dy) {
      const oi::Rect moved{std::clamp(roi.x + dx, 0, sensor.width - roi.width), std::clamp(roi.y + dy, 0, sensor.height - roi.height), roi.width,
                           roi.height};
      const oi::Rect raw = oi::uncorrected_rect(moved, sensor.width, sensor.height, 0, mirrored);
      set_group(g, {std::int64_t{raw.x}, std::int64_t{raw.y}, std::int64_t{raw.width}, std::int64_t{raw.height}});
    };
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(col::vec(col::kTextDim), "Move ROI");
    ImGui::TableNextColumn();
    const float bs = ImGui::GetFrameHeight();
    const int step = roi_step_;
    const struct {
      const char* id;
      Icon icon;
      int dx, dy;
      const char* help;
    } arrows[] = {{"left", Icon::Left, -step, 0, "Move the ROI left"},
                  {"up", Icon::Up, 0, -step, "Move the ROI up"},
                  {"down", Icon::Down, 0, step, "Move the ROI down"},
                  {"right", Icon::Right, step, 0, "Move the ROI right"}};
    for (const auto& a : arrows) {
      if (ui::icon_button(a.id, a.icon, nullptr, Tone::Neutral, true, bs)) move(a.dx, a.dy);
      if (ImGui::IsItemHovered()) ui::tooltip("%s by %d px, on the sensor", a.help, step);
      ImGui::SameLine(0, 4);
    }
    ImGui::SameLine(0, 4);
    ImGui::SetNextItemWidth(ImGui::CalcTextSize("128 px").x + ImGui::GetFrameHeight() + 2 * ImGui::GetStyle().FramePadding.x);
    char cur[16];
    std::snprintf(cur, sizeof cur, "%d px", step);
    if (ImGui::BeginCombo("##step", cur)) {
      for (int s : {8, 32, 128}) {
        char l[16];
        std::snprintf(l, sizeof l, "%d px", s);
        if (ImGui::Selectable(l, s == step)) roi_step_ = s;
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ui::tooltip("How far each arrow moves the ROI. Its size is set in the Rig.");
    if (after) after();  // the frame's size and rate, beside the arrows when there is room
  }

  /// Whether an eye's region is set (all four parts are not 0: otherwise it is automatic).
  bool region_is_set(oi::Eye eye) {
    const std::string p = std::string("eyes.") + oi::to_string(eye) + ".";
    return number(p + "width") > 0 && number(p + "height") > 0;
  }

  /// Under a camera (D579): *Set region* for an eye on a one-eye camera that has none, *Full frame* for one that has,
  /// and what the ROI takes away of a region (said, never moved).
  void draw_region_controls(int camera, const std::string& sees, const std::vector<oi::EyeRegion>& views, const oi::Rect& roi) {
    bool any = false;
    for (const auto& m : views) {
      if (m.both || m.camera != camera) continue;
      if (eye_mapping()[static_cast<std::size_t>(oi::index(m.eye))].camera != camera) continue;
      any = any || region_is_set(m.eye) || oi::sees_one_eye(sees);
    }
    if (!any) return;
    ImGui::Spacing();
    ui::caption("Eye region: where the eye is looked for. It does not change the recorded video, only what is analyzed.");
    for (const auto& m : views) {
      if (m.both || m.camera != camera) continue;
      const oi::Eye eye = m.eye;
      const auto first = eye_mapping()[static_cast<std::size_t>(oi::index(eye))];
      if (first.camera != camera) continue;  // the region setting is the eye's first view's
      const std::string p = std::string("eyes.") + oi::to_string(eye) + ".";
      const bool set = region_is_set(eye);
      ImGui::PushID(static_cast<int>(eye));
      if (!set) {
        if (oi::sees_one_eye(sees)) {
          if (ImGui::SmallButton("Set region")) {
            set_group_by_prefix(p, {roi.x, roi.y, roi.width, roi.height});
          }
          if (ImGui::IsItemHovered()) ui::tooltip("%s: put a region on the frame to drag and resize. Without one the whole frame is used, wherever the ROI is.", eye_name(eye));
          ImGui::SameLine(0, 8);
          ImGui::TextColored(col::vec(col::kTextDim), "%s \xC2\xB7 whole frame", eye_name(eye));
        }
      } else {
        const oi::Rect region{static_cast<int>(number(p + "x")), static_cast<int>(number(p + "y")), static_cast<int>(number(p + "width")),
                              static_cast<int>(number(p + "height"))};
        const oi::RegionFit fit = oi::region_fit(region, roi);
        if (ImGui::SmallButton("Full frame")) set_group_by_prefix(p, {0, 0, 0, 0});
        if (ImGui::IsItemHovered()) ui::tooltip("Take %s's region away: the whole frame is used.", eye_name(eye));
        if (fit == oi::RegionFit::Cut || fit == oi::RegionFit::Outside) {
          ImGui::SameLine(0, 8);
          ImGui::TextColored(col::vec(col::kWarn), fit == oi::RegionFit::Cut ? "%s region is cut by the ROI" : "%s region is outside the ROI: the whole frame is used",
                             eye_name(eye));
        }
      }
      ImGui::PopID();
    }
  }

  /// Sets a rectangle by its prefix ("eyes.left."): its four parts as one change.
  void set_group_by_prefix(const std::string& p, const std::array<int, 4>& r) {
    client_->set_together({{p + "x", std::int64_t{r[0]}}, {p + "y", std::int64_t{r[1]}}, {p + "width", std::int64_t{r[2]}}, {p + "height", std::int64_t{r[3]}}},
                          [this](const oi::Client::Reply& rep) {
                            if (!rep.ok) notify(rep.error, true);
                          });
  }

  void begin_drag_edit() { client_->begin_edit(drag_.prefix.substr(0, drag_.prefix.size() - 1)); }

  /// Writes each eye's current region into its settings, so dragging starts from what's shown
  /// (a region of all zeros means "as the source says" or "half the image").
  void make_custom(const std::array<oi::EyeRegion, oi::kEyeCount>& mapping, const std::vector<oi::FrameRef>& frames, int camera) {
    for (oi::Eye eye : oi::eyes_fixed_by_drag(mapping, camera)) {  // only this camera's eyes (D579)
      const auto& m = mapping[static_cast<std::size_t>(oi::index(eye))];
      if (m.camera < 0 || m.camera >= static_cast<int>(frames.size()) || !frames[static_cast<std::size_t>(m.camera)]) continue;
      const std::string p = std::string("eyes.") + oi::to_string(eye) + ".";
      if (number(p + "width") > 0 && number(p + "height") > 0) continue;
      const oi::Rect r = visible_region(*frames[static_cast<std::size_t>(m.camera)], m.region);
      client_->set_together({{p + "x", std::int64_t{r.x}}, {p + "y", std::int64_t{r.y}}, {p + "width", std::int64_t{r.width}},
                             {p + "height", std::int64_t{r.height}}});
    }
  }

  void update_drag() {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const int dx = static_cast<int>(std::lround((mouse.x - drag_.mouse0.x) / drag_.scale));
    const int dy = static_cast<int>(std::lround((mouse.y - drag_.mouse0.y) / drag_.scale));
    const oi::Rect& bounds = drag_.bounds;
    int x0 = drag_.rect0.x;
    int y0 = drag_.rect0.y;
    int x1 = x0 + drag_.rect0.width;
    int y1 = y0 + drag_.rect0.height;
    if (drag_.mode == 0) {
      const int mx = std::clamp(dx, bounds.x - x0, bounds.x + bounds.width - x1);
      const int my = std::clamp(dy, bounds.y - y0, bounds.y + bounds.height - y1);
      x0 += mx;
      x1 += mx;
      y0 += my;
      y1 += my;
    } else {
      const int min_size = 16;
      if (drag_.mode == 1 || drag_.mode == 3) x0 = std::clamp(x0 + dx, bounds.x, x1 - min_size);
      if (drag_.mode == 2 || drag_.mode == 4) x1 = std::clamp(x1 + dx, x0 + min_size, bounds.x + bounds.width);
      if (drag_.mode == 1 || drag_.mode == 2) y0 = std::clamp(y0 + dy, bounds.y, y1 - min_size);
      if (drag_.mode == 3 || drag_.mode == 4) y1 = std::clamp(y1 + dy, y0 + min_size, bounds.y + bounds.height);
    }
    // The region's four numbers as one change (UI-SPEC 13.3): a frame never sees half a move.
    client_->set_together({{drag_.prefix + "x", std::int64_t{x0}},
                           {drag_.prefix + "y", std::int64_t{y0}},
                           {drag_.prefix + "width", std::int64_t{x1 - x0}},
                           {drag_.prefix + "height", std::int64_t{y1 - y0}}},
                          [this](const oi::Client::Reply& r) {
                            if (!r.ok) notify(r.error, true);
                          });
  }

  // ---- Monitor (UI-SPEC 6) ----

  void draw_monitor_header() {
    const float right_w = 90 + 130 + 12 + 130 + 12;
    ImGui::SameLine(ImGui::GetWindowWidth() - right_w - ImGui::GetStyle().WindowPadding.x);
    const float y = ImGui::GetCursorPosY() + (34 - ImGui::GetFrameHeight()) * 0.5f;
    ImGui::SetCursorPosY(y);
    {
      // Pause freezes every panel on the one time axis (UI-SPEC 6.1, D592); while paused it is Resume, back to live at the window set.
      if (ui::icon_button("pause", monitor_paused_ ? Icon::Play : Icon::Pause, monitor_paused_ ? "Resume" : "Pause",
                          monitor_paused_ ? Tone::Primary : Tone::Neutral, true, 0, 130)) {
        if (monitor_paused_) monitor_paused_ = false;
        else monitor_pause_requested_ = true;  // draw_monitor takes the newest row's time
      }
      if (ImGui::IsItemHovered()) ui::tooltip(monitor_paused_ ? "Back to the live traces." : "Freeze the panels; then drag to scroll back, the wheel zooms.");
      ImGui::SameLine(0, 12);
      ImGui::SetCursorPosY(y);
    }
    if (ui::icon_button("addpanel", Icon::Plus, "Add panel", Tone::Neutral, true, 0, 130)) ImGui::OpenPopup("Add panel");
    if (ImGui::BeginPopup("Add panel")) {
      const auto panels = monitor_panels();
      auto offer = [&](const PanelInfo& k) {
        if (std::find(panels.begin(), panels.end(), k.id) != panels.end()) return false;
        if (ImGui::Selectable(k.title.c_str())) {
          auto p = panels;
          p.push_back(k.id);
          set_monitor_panels(p);
        }
        if (ImGui::IsItemHovered() && !k.help.empty()) ui::tooltip("%s", k.help.c_str());
        return true;
      };
      // One list, grouped by what is measured (the output's family), each by its name from the definition.
      bool any = false;
      const auto offered = panels_offered();
      std::vector<std::string> groups;
      for (const auto& k : offered) {
        if (std::find(groups.begin(), groups.end(), k.group) == groups.end()) groups.push_back(k.group);
      }
      for (const auto& group : groups) {
        bool header = false;
        for (const auto& k : offered) {
          if (k.group != group || std::find(panels.begin(), panels.end(), k.id) != panels.end()) continue;
          if (!header) {
            if (any) ImGui::Separator();
            ImGui::TextDisabled("%s", group.c_str());
            header = true;
          }
          any = offer(k) || any;
        }
      }
      if (!any) ImGui::TextDisabled("Every available panel is shown.");
      ImGui::Separator();
      ImGui::TextDisabled("What the steps produce is offered here.");
      ImGui::EndPopup();
    }
    ImGui::SameLine(0, 12);
    ImGui::SetCursorPosY(y);
    ImGui::SetNextItemWidth(90);
    char current[16];
    std::snprintf(current, sizeof current, "%.0f s", trace_window_);
    if (ImGui::BeginCombo("##window", current)) {
      for (double w : {2.0, 5.0, 10.0, 20.0}) {
        char l[16];
        std::snprintf(l, sizeof l, "%.0f s", w);
        if (ImGui::Selectable(l, w == trace_window_)) {
          trace_window_ = w;
          monitor_view_span_ = w;  // paused: the window again, the zoom dropped
        }
      }
      ImGui::EndCombo();
    }
    if (ImGui::IsItemHovered()) ui::tooltip("How much time the panels show.");
  }

  /// The events the traces show, on the traces' own time (the set time; a file's, its own): each event carries its `time` in it. A
  /// saccade or blink from its start to its end (or, without a start in view, its duration back); a mark from another program as a
  /// tick. `window` and `now` choose which are recent: `now` is the newest row's time, where a span still going ends.
  void collect_events(double window, double now, std::vector<Span>& spans, std::vector<Tick>& ticks) {
    const auto events = client_->recent_events();
    std::array<double, 4> open{NAN, NAN, NAN, NAN};  // saccade L, R, blink L, R: start times
    for (const auto& ev : events) {
      if (!(ev.time >= now - window - 2)) continue;  // not recent (or no time: not placed)
      const bool saccade = ev.type.rfind("saccade_", 0) == 0;
      const bool blink = ev.type.rfind("blink_", 0) == 0;
      if (saccade || blink) {
        if (!ev.data.is_object()) continue;
        const int eye = ev.data.value("eye", "left") == "right" ? 1 : 0;
        const std::size_t slot = static_cast<std::size_t>((blink ? 2 : 0) + eye);
        if (ev.type.size() > 6 && ev.type.compare(ev.type.size() - 6, 6, "_start") == 0) {
          open[slot] = ev.time;  // its onset
        } else {
          // From its start (or, without one in view, its duration back), to when it ended.
          const double start = !std::isnan(open[slot]) ? open[slot] : ev.time - ev.data.value("duration_s", 0.0);
          spans.push_back({start, ev.time, blink, eye});
          open[slot] = NAN;
        }
        continue;
      }
      // Events from other programs (event.add): ticks. Not the engine's own bookkeeping, nor its frame-loss notes (they
      // come in bursts, their text unreadable on the traces; the Events list and the log have them).
      if (ev.source == "state" || ev.source == "settings" || ev.source == "command" || ev.source == "core" || ev.source == "frames") continue;
      if (ev.source.find('.') != std::string::npos) continue;  // analysis steps
      ticks.push_back({ev.time, ev.message});
    }
    // Still going: up to the newest row. A start whose end never came (the pupil was lost, the video looped)
    // is dropped after a while instead of shading everything after it.
    for (std::size_t i = 0; i < open.size(); ++i) {
      const double max_open = i >= 2 ? 2.0 : 0.5;
      if (!std::isnan(open[i]) && now - open[i] < max_open) spans.push_back({open[i], now, i >= 2, static_cast<int>(i % 2)});
    }
  }

  void draw_monitor(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample) {
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float thumbs_w = thumbs_width(avail.x);
    const float gap = 16;

    // Data.
    // The traces (ENGINE-SPEC 5.10): the columns the panels plot, in the set's time (the real time of each measurement, SPEC 9.5): 0 is
    // the newest row's, and the window the seconds before it. When rows arrived is only for debugging.
    if (monitor_paused_ && monitor_pause_file_ != stats_.seekable) monitor_paused_ = false;  // another kind of source: live again
    // Paused: the window scrolled to, by the set time (a file's: its own time; the newest row's, when it was paused, is the axis's 0).
    double newest_now = NAN;  // the live newest row's time (a file: the time in it of the frame shown)
    if (monitor_paused_ || monitor_pause_requested_) {
      if (stats_.seekable) {
        newest_now = client_->trace_of_file(0.0, 0.0, 1).file_now;
      } else {
        const oi::Traces tip = client_->trace_last(0.05, 4);
        if (!tip.time.empty()) newest_now = tip.time.back();
      }
    }
    // Waits for the first row, if there is none yet (--monitor-pause: for the seconds it scrolls back, so there is something to see).
    const bool pause_ready = std::isfinite(newest_now) && (monitor_scroll_span_ <= 0 || newest_now > monitor_scroll_back_ + monitor_scroll_span_ + 1);
    if (monitor_pause_requested_ && pause_ready) {
      monitor_pause_requested_ = false;
      monitor_paused_ = true;
      monitor_pause_file_ = stats_.seekable;
      monitor_origin_ = monitor_view_end_ = newest_now;
      monitor_view_span_ = trace_window_;
      if (monitor_scroll_span_ > 0) monitor_view_span_ = std::exchange(monitor_scroll_span_, 0.0);
      monitor_view_end_ -= std::exchange(monitor_scroll_back_, 0.0);
    }
    // A run that started again (the set time went back) or one with nothing: live again.
    if (monitor_paused_ && !monitor_pause_file_ && std::isfinite(newest_now) && newest_now < monitor_origin_ - 1e-6) monitor_paused_ = false;
    const double window = monitor_paused_ ? monitor_view_span_ : trace_window_;
    const double axis_end = monitor_paused_ ? monitor_view_end_ - monitor_origin_ : 0.0;  // the axis's right edge: 0 live
    oi::Traces traces;
    if (!monitor_paused_) traces = client_->trace_last(window, 2000);
    else if (!monitor_pause_file_) traces = client_->trace_between(monitor_view_end_ - monitor_view_span_, monitor_view_end_, 2000);
    // A file playing (SPEC 16): the plot follows the file, not the clock. 0 is the frame shown, a
    // pause holds the plot still, a seek moves it with the position; what was processed of the
    // file in the last seconds shows at its place in it, the newest of each frame, and a part not
    // processed (skipped by a seek) is a gap.
    // (A pause adds no rows: what plays is known from the source, not from the last seconds.)
    const bool file = monitor_paused_ ? monitor_pause_file_ : stats_.seekable || (!traces.file_t.empty() && std::isfinite(traces.file_t.back()));
    // A file: the window before the frame shown, by time in the file, the newest of each frame
    // (the engine keeps 40 s of the file either side of it, whenever processed).
    // Paused (D592): the window scrolled to, in the file's time, around the frame shown now.
    if (file) {
      traces = monitor_paused_ && std::isfinite(newest_now)
                   ? client_->trace_of_file(newest_now - (monitor_view_end_ - monitor_view_span_), monitor_view_end_ - newest_now, 4000)
                   : client_->trace_of_file(window, 0.0, 4000);
    }
    const double f_now = file && std::isfinite(traces.file_now) ? traces.file_now : 0.0;
    // The rows plotted, in order (indexes into the traces; -1: a break in the line), and when each is.
    std::vector<long> rows;
    std::vector<double> when;  // seconds: each frame's time (the camera's, a file's its own); never when its row arrived
    if (!file) {
      for (std::size_t i = 0; i < traces.time.size(); ++i) {
        rows.push_back(static_cast<long>(i));
        when.push_back(traces.time[i]);
      }
    } else {
      // A gap wherever frames of the file weren't processed (skipped by a seek, or passed over
      // while scrolling): frames more than two apart (one the live path skipped is joined) aren't
      // joined by a line (the PI, 2026-11-17: "I would rather have gaps").
      const auto most = static_cast<std::int64_t>(2 * std::max<std::size_t>(1, traces.stride));
      for (std::size_t k = 0; k < traces.file_t.size(); ++k) {
        const double f = traces.file_t[k];
        if (k > 0 && k < traces.position.size() && traces.position[k] - traces.position[k - 1] > most) {
          rows.push_back(-1);
          when.push_back(f);
        }
        rows.push_back(static_cast<long>(k));
        when.push_back(f);
      }
    }
    const double now0 = monitor_paused_ ? monitor_origin_ : file ? f_now : traces.time.empty() ? 0.0 : traces.time.back();  // the newest row's time (paused: when it was paused)
    const std::size_t n = rows.size();
    // Rows with a gap (or the end) on both sides: drawn as dots.
    std::vector<bool> lone(n, false);
    if (file) {
      for (std::size_t i = 0; i < n; ++i) {
        if (rows[i] < 0) continue;
        const bool before = i == 0 || rows[i - 1] < 0;
        const bool after = i + 1 == n || rows[i + 1] < 0;
        lone[i] = before && after;
      }
    }
    std::vector<double> t(n);
    for (std::size_t i = 0; i < n; ++i) t[i] = when[i] - now0;
    auto column = [&](const std::string& name) {  // as doubles for ImPlot; NaN where not kept
      std::vector<double> out(n, NAN);
      if (const auto* c = traces.column(name)) {
        for (std::size_t i = 0; i < n; ++i) {
          if (rows[i] >= 0) out[i] = (*c)[static_cast<std::size_t>(rows[i])];
        }
      }
      return out;
    };
    // What each panel plots, from the engine: its lines, each named and whose (panels of any output too).
    const auto panel_list = client_->query("monitor.panels");
    const std::set<std::string> hidden_lines = monitor_hidden_lines();
    auto hidden = [&](const std::string& label) { return hidden_lines.count(label) > 0; };
    std::vector<Span> spans;
    std::vector<Tick> ticks;
    collect_events(monitor_paused_ ? window - axis_end : file ? 10.0 : window, now0, spans, ticks);  // a file: those of the rows kept

    // Panels.
    auto panels = monitor_panels();
    // The eyes on the left, the traces beside them; under the eyes, the head, when a step gives
    // its pose.
    const auto produced = produced_outputs();
    if (std::find(produced.begin(), produced.end(), "oi/head/orientation") != produced.end()) {
      ImGui::BeginChild("##left", ImVec2(thumbs_w, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
      const float head_h = head_pose_height(thumbs_w);
      draw_camera_thumbs(frames, sample, thumbs_w, std::max(80.0f, ImGui::GetContentRegionAvail().y - head_h - 12));
      ImGui::Dummy(ImVec2(0, 4));
      draw_head_pose(sample, thumbs_w);
      ImGui::EndChild();
    } else {
      draw_camera_thumbs(frames, sample, thumbs_w);
    }
    ImGui::SameLine(0, gap);
    ImGui::BeginChild("##panels", ImVec2(avail.x - thumbs_w - gap, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar);
    if (panels.empty()) {
      empty_state("No panels: add one with + Add panel.");
    }
    if (monitor_paused_) {
      ImGui::TextColored(col::vec(col::kTextFaint), "Paused: drag to scroll back, the wheel zooms, double click for the window again. 0 is when it was paused.");
    }
    // Positions in the image's pixels: degrees need a calibration (the one place the Monitor says so; a one-point one is enough).
    if (std::find(produced.begin(), produced.end(), "oi/eye/angles") == produced.end()) {
      bool pixels = false;
      for (const auto& p : panels) {
        const auto k = panel_info(*panel_list, p);
        pixels = pixels || (k && k->units == "px");
      }
      if (pixels) ImGui::TextColored(col::vec(col::kTextFaint), "In image pixels. A one-point calibration is enough to get a rough approximation in degrees.");
    }
    // Tight: each panel's header one line of text right over its plot, a small gap between panels.
    const float head_h = ImGui::GetTextLineHeight();
    const float head_gap = 2;
    const float panel_gap = 10;
    // Every plot area the same height: the bottom panel is taller by its time axis (the tick labels
    // and "seconds"), as measured on the frame before.
    const float ph = panels.empty() ? 0
                                    : std::max(120.0f, (ImGui::GetContentRegionAvail().y - panel_gap * static_cast<float>(panels.size() - 1) -
                                                        time_axis_h_) /
                                                           static_cast<float>(panels.size()));
    float area_top = 0, area_bottom = 0;  // a panel's plot area without the time axis, and the bottom one's
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, head_gap));
    ImPlot::PushStyleVar(ImPlotStyleVar_PlotPadding, ImVec2(8, 7));  // room for the top tick's label
    int move_from = -1;
    int move_to = -1;
    int remove = -1;
    const bool aligned = ImPlot::BeginAlignedPlots("##monitor_plots");  // the plots' left edges line up whatever their tick labels' widths
    for (std::size_t pi = 0; pi < panels.size(); ++pi) {
      const auto k = panel_info(*panel_list, panels[pi]);
      if (!k) continue;
      const bool last = pi + 1 == panels.size();
      // Its lines, colored by whose they are: the eyes theirs (a second number of an eye lighter),
      // both eyes together white, the others in turn. A name keeps one color within the panel.
      struct Line {
        std::string column, label, eye;
        ImU32 color = 0;
      };
      std::vector<Line> lines;
      std::vector<std::pair<std::string, ImU32>> key;  // each name once, in order
      if (panel_list->contains("lines") && panel_list->at("lines").contains(panels[pi])) {
        std::size_t other = 0, of_eye[2] = {0, 0};
        for (const auto& l : panel_list->at("lines").at(panels[pi])) {
          Line line{l.value("column", ""), l.value("label", ""), l.value("eye", "")};
          const auto named = std::find_if(key.begin(), key.end(), [&](const auto& k) { return k.first == line.label; });
          if (named != key.end()) {
            line.color = named->second;
          } else {
            const int e = line.eye == "left" ? 0 : line.eye == "right" ? 1 : -1;
            if (e >= 0) {
              const ImU32 shades[2][2] = {{col::kLeft, col::kLeftLight}, {col::kRight, col::kRightLight}};
              line.color = shades[e][of_eye[e]++ % 2];
            } else {
              line.color = line.eye == "both" ? col::kBoth : col::kLines[other++ % std::size(col::kLines)];
            }
            key.emplace_back(line.label, line.color);
          }
          lines.push_back(std::move(line));
        }
      }
      // An eye's saccades and blinks are shaded unless every line of that eye here is hidden.
      bool eye_shaded[2] = {true, true};
      for (int e = 0; e < 2; ++e) {
        bool has = false, shown = false;
        for (const auto& l : lines) {
          if (l.eye != oi::eye_key(e)) continue;
          has = true;
          shown = shown || !hidden(l.label);
        }
        eye_shaded[e] = !has || shown;
      }
      // What it plots: each line shown, its numbers (Velocity: each eye's speed, from its two lines).
      struct Series {
        std::string id;
        ImU32 color = 0;
        std::vector<double> y;
      };
      std::vector<Series> series;
      for (const auto& l : lines) {
        if (!hidden(l.label)) series.push_back({l.label + "##" + l.column, l.color, column(l.column)});
      }
      // Its y axis (UI-SPEC 6.1, the PI 2026-11-17): fitted to the data, or a fixed range, a fixed
      // middle, or both; kept with the profile (monitor.panels axes).
      const oi::Json axes = panel_list->value("axes", oi::Json::object());
      const oi::Json axis = axes.value(panels[pi], oi::Json::object());
      const bool fixed_span = axis.contains("span"), fixed_center = axis.contains("center");
      // The values in view, and their median: the middle of a panel, which an outlier hardly moves (never the midpoint of min and max).
      std::vector<double> all;
      for (const auto& s : series) {
        for (double y : s.y) {
          if (std::isfinite(y)) all.push_back(y);
        }
      }
      std::optional<double> median;
      if (!all.empty()) {
        std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2), all.end());
        median = all[all.size() / 2];
      }
      auto set_axis = [&](oi::Json a) {
        oi::Json all = axes;
        if (a.empty()) {
          all.erase(panels[pi]);
        } else {
          all[panels[pi]] = std::move(a);
        }
        run("monitor.panels", {{"axes", all}});
      };
      const auto shown = last_view_.find(panels[pi]);  // the range it showed last frame
      ImGui::PushID(static_cast<int>(pi));
      // Header: title and units, the key, then the axis's controls, up, down, remove on the right.
      const float bs = head_h;
      const float axis_w = mini_width("Range") + 4 + mini_width("Zero") + (fixed_span ? 4 + mini_width("+") + 4 + mini_width("−") : 0) + 12;
      const float right_x = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - 3 * (bs + 4) - axis_w;
      ImGui::TextUnformatted(k->title.c_str());
      if (ImGui::IsItemHovered() && !k->help.empty()) ui::tooltip("%s", k->help.c_str());
      ImGui::SameLine(0, 6);
      ImGui::TextColored(col::vec(col::kTextFaint), "%s", k->units.c_str());
      // The key: each line by name; a click hides or shows that name on every panel. What doesn't
      // fit before the buttons is counted, its names on hover.
      float key_x = ImGui::GetItemRectMax().x;
      for (std::size_t ki = 0; ki < key.size(); ++ki) {
        const float space = ki == 0 ? 16 : 12;
        const float w = legend_toggle_width(key[ki].first.c_str());
        const float more = ki + 1 < key.size() ? 40 : 0;  // room for "+N"
        if (key_x + space + w + more > right_x - 12) {
          ImGui::SameLine(0, space);
          ImGui::TextColored(col::vec(col::kTextDim), "+%zu", key.size() - ki);
          if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            ui::tooltip("Click to show or hide the other %zu lines (or widen the window).", key.size() - ki);
          }
          if (ImGui::IsItemClicked()) ImGui::OpenPopup("##morelines");
          // The ones that don't fit, to show or hide like the others.
          if (ImGui::BeginPopup("##morelines")) {
            for (std::size_t r = ki; r < key.size(); ++r) {
              const std::string& label = key[r].first;
              ImGui::PushID(static_cast<int>(r));
              if (legend_toggle(label.c_str(), key[r].second, !hidden(label))) {
                set_monitor_line_hidden(label, !hidden(label));
              }
              ImGui::PopID();
            }
            ImGui::EndPopup();
          }
          break;
        }
        ImGui::SameLine(0, space);
        const std::string& label = key[ki].first;
        if (legend_toggle(label.c_str(), key[ki].second, !hidden(label))) {
          set_monitor_line_hidden(label, !hidden(label));
        }
        key_x = ImGui::GetItemRectMax().x;
      }
      ImGui::SameLine(right_x - ImGui::GetWindowPos().x + ImGui::GetScrollX());
      if (mini_button("range", "Range", fixed_span, bs)) {
        oi::Json a = axis;
        if (fixed_span) {
          a.erase("span");
        } else {
          const double span = shown != last_view_.end() ? shown->second.second - shown->second.first : 0.0;
          a["span"] = span > 0 && std::isfinite(span) ? span : 1.0;
        }
        set_axis(a);
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip(fixed_span ? "Fixed range: click to fit the data again."
                               : "Keep this range (zoom with + and −); its middle follows the data's median, unless Zero "
                                 "is fixed too.");
      }
      ImGui::SameLine(0, 4);
      if (mini_button("zero", "Zero", fixed_center, bs)) {
        oi::Json a = axis;
        if (fixed_center) {
          a.erase("center");
        } else {
          a["center"] = median.value_or(0.0);
        }
        set_axis(a);
      }
      if (ImGui::IsItemHovered()) {
        ui::tooltip(fixed_center ? "Fixed middle: click to let it follow the data."
                                 : "Keep the axis's middle where it is; the range fits the data around it, unless Range "
                                   "is fixed too.");
      }
      if (fixed_span) {
        const double span = axis["span"].get<double>();
        ImGui::SameLine(0, 4);
        if (mini_button("in", "+", false, bs)) {
          oi::Json a = axis;
          a["span"] = span / 1.5;
          set_axis(a);
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Zoom in: a smaller range");
        ImGui::SameLine(0, 4);
        if (mini_button("out", "−", false, bs)) {
          oi::Json a = axis;
          a["span"] = span * 1.5;
          set_axis(a);
        }
        if (ImGui::IsItemHovered()) ui::tooltip("Zoom out: a larger range");
      }
      ImGui::SameLine(0, 12);
      if (ui::icon_button("up", Icon::Up, nullptr, Tone::Ghost, pi > 0, bs)) {
        move_from = static_cast<int>(pi);
        move_to = static_cast<int>(pi) - 1;
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Move up");
      ImGui::SameLine(0, 4);
      if (ui::icon_button("down", Icon::Down, nullptr, Tone::Ghost, !last, bs)) {
        move_from = static_cast<int>(pi);
        move_to = static_cast<int>(pi) + 1;
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Move down");
      ImGui::SameLine(0, 4);
      if (ui::icon_button("remove", Icon::Close, nullptr, Tone::Ghost, true, bs)) remove = static_cast<int>(pi);
      if (ImGui::IsItemHovered()) ui::tooltip("Remove this panel");

      const float plot_h = ph - head_h - head_gap + (last ? time_axis_h_ : 0);
      const ImPlotFlags pf = ImPlotFlags_NoTitle | ImPlotFlags_NoMouseText | ImPlotFlags_NoLegend | ImPlotFlags_NoMenus | ImPlotFlags_NoInputs;
      // A fixed range or middle: the limits from them, the rest from the data in view (its median,
      // or how far it goes from the middle).
      const bool fixed = fixed_span || fixed_center;
      double y_lo = 0, y_hi = 1;
      if (fixed) {
        const double center = fixed_center ? axis["center"].get<double>() : median.value_or(shown != last_view_.end() ? (shown->second.first + shown->second.second) * 0.5 : 0.0);
        double span = 1.0;
        if (fixed_span) {
          span = axis["span"].get<double>();
        } else {
          double most = 0;
          for (double y : all) most = std::max(most, std::abs(y - center));
          if (most > 0) span = 2.2 * most;
        }
        y_lo = center - span * 0.5;
        y_hi = center + span * 0.5;
      }
      if (ImPlot::BeginPlot("##p", ImVec2(-1, plot_h), pf)) {
        ImPlot::SetupAxes(last ? "seconds" : nullptr, nullptr, last ? 0 : ImPlotAxisFlags_NoTickLabels,
                          fixed ? 0 : ImPlotAxisFlags_AutoFit | ImPlotAxisFlags_RangeFit);
        ImPlot::SetupAxisLimits(ImAxis_X1, axis_end - window, axis_end, ImPlotCond_Always);
        if (fixed) ImPlot::SetupAxisLimits(ImAxis_Y1, y_lo, y_hi, ImPlotCond_Always);
        // Dragging scrolls back in time and the wheel zooms the span (pausing a live plot first), a double click gives the window back
        // (UI-SPEC 6.1, D592). A file too: its plots hold still while it plays on.
        // The pointer over the plot's area (our own test: with NoInputs ImPlot leaves the plot out of the input handling).
        const ImGuiIO& io = ImGui::GetIO();
        const bool over_plot = ImGui::IsMouseHoveringRect(ImPlot::GetPlotPos(), ImVec2(ImPlot::GetPlotPos().x + ImPlot::GetPlotSize().x, ImPlot::GetPlotPos().y + ImPlot::GetPlotSize().y), false) &&
                               ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        if (over_plot) {
          const float plot_w = std::max(1.0f, ImPlot::GetPlotSize().x);
          const bool dragging = ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && io.MouseDelta.x != 0;
          const bool zooming = io.MouseWheel != 0;
          if ((dragging || zooming) && !monitor_paused_) {
            monitor_pause_requested_ = true;  // taken on the next frame: the view starts at the newest row, the window set
          } else if (dragging || zooming || ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            if (dragging) monitor_view_end_ -= static_cast<double>(io.MouseDelta.x) / plot_w * monitor_view_span_;
            if (zooming) {
              const double frac = std::clamp(static_cast<double>(io.MousePos.x - ImPlot::GetPlotPos().x) / plot_w, 0.0, 1.0);
              const double at = monitor_view_end_ - monitor_view_span_ * (1.0 - frac);  // the time under the pointer stays put
              monitor_view_span_ = std::clamp(monitor_view_span_ * std::pow(1.25, -static_cast<double>(io.MouseWheel)), 0.05, oi::kTraceHistorySeconds);
              monitor_view_end_ = at + monitor_view_span_ * (1.0 - frac);
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) monitor_view_span_ = trace_window_;
            // Not past the newest row, nor further back than the engine keeps.
            if (std::isfinite(newest_now)) {
              // A file keeps 40 s of its processed frames either side of the one shown (ENGINE-SPEC 5.10).
              const double kept = monitor_pause_file_ ? 40.0 : oi::kTraceHistorySeconds;
              monitor_view_end_ = std::clamp(monitor_view_end_, newest_now - kept + monitor_view_span_, monitor_pause_file_ ? newest_now + 40.0 : newest_now);
            }
          }
        }
        // Saccades and blinks as shaded spans, events from programs as ticks.
        ImDrawList* dl = ImPlot::GetPlotDrawList();
        const ImVec2 pp = ImPlot::GetPlotPos();
        const ImVec2 ps = ImPlot::GetPlotSize();
        (last ? area_bottom : area_top) = ps.y;
        {
          const ImPlotRect shown_now = ImPlot::GetPlotLimits();
          last_view_[panels[pi]] = {shown_now.Y.Min, shown_now.Y.Max};
        }
        ImPlot::PushPlotClipRect();
        for (const auto& sp : spans) {
          if (!eye_shaded[sp.eye == 1 ? 1 : 0]) continue;
          const double a = sp.t0 - now0, b = sp.t1 - now0;
          if (std::isnan(a) || std::isnan(b) || b < a) continue;
          const float x0 = ImPlot::PlotToPixels(a, 0).x;
          const float x1 = std::max(x0 + 1.0f, ImPlot::PlotToPixels(b, 0).x);
          // Saccades: a light band (both eyes usually together); blinks: a darker one.
          const ImU32 c = sp.blink ? IM_COL32(0, 0, 0, 90) : IM_COL32(255, 255, 255, 16);
          dl->AddRectFilled(ImVec2(x0, pp.y), ImVec2(x1, pp.y + ps.y), c);
        }
        // Events from programs are a line each; their text is in the Events list and the log (labels came out over each other).
        for (const auto& tk : ticks) {
          const double at = tk.t - now0;
          if (std::isnan(at)) continue;
          const float px = ImPlot::PlotToPixels(at, 0).x;
          dl->AddLine(ImVec2(px, pp.y), ImVec2(px, pp.y + ps.y), col::rgb(0xF5A524, 170), 1.2f);
        }
        // Nothing to draw: say why, in the plot.
        {
          // Of every line of the panel, the hidden ones too: hiding all of them is not "no data".
          const bool any_data = std::any_of(lines.begin(), lines.end(), [&](const Line& l) {
            const auto y = column(l.column);
            return std::any_of(y.begin(), y.end(), [](double v) { return std::isfinite(v); });
          });
          if (!any_data) {
            std::string why = lines.empty() ? "No step produces " + k->title + "." : "No data yet.";
            // The eye angles come from a gaze calibration (a one-point one is enough): the one panel that says so.
            if (panels[pi].rfind("oi/eye/angles", 0) == 0) why += " A one-point calibration is enough to get a rough approximation in degrees.";
            dl->AddText(ImVec2(pp.x + 12, pp.y + 10), col::kTextFaint, why.c_str());
          }
        }
        ImPlot::PopPlotClipRect();
        for (const auto& s : series) {
          ImPlot::SetNextLineStyle(col::vec(s.color));
          ImPlot::PlotLine(s.id.c_str(), t.data(), s.y.data(), static_cast<int>(n));
          // A frame alone between gaps (passed while scrolling): a dot, as a line can't show it.
          std::vector<double> lone_x, lone_y;
          for (std::size_t i = 0; i < n; ++i) {
            if (!lone[i] || std::isnan(s.y[i])) continue;
            lone_x.push_back(t[i]);
            lone_y.push_back(s.y[i]);
          }
          if (!lone_x.empty()) {
            ImPlot::SetNextMarkerStyle(ImPlotMarker_Circle, 2.0f, col::vec(s.color), 0.0f);
            ImPlot::PlotScatter(("##lone" + s.id).c_str(), lone_x.data(), lone_y.data(), static_cast<int>(lone_x.size()));
          }
        }
        ImPlot::EndPlot();
      }
      ImGui::PopID();
      if (!last) ImGui::SetCursorPosY(ImGui::GetCursorPosY() + panel_gap - head_gap);
    }
    if (aligned) ImPlot::EndAlignedPlots();
    ImPlot::PopStyleVar();
    ImGui::PopStyleVar();
    if (area_top > 0 && area_bottom > 0) time_axis_h_ = std::clamp(time_axis_h_ + area_top - area_bottom, 0.0f, 200.0f);
    if (move_from >= 0) {
      std::swap(panels[static_cast<std::size_t>(move_from)], panels[static_cast<std::size_t>(move_to)]);
      set_monitor_panels(panels);
    } else if (remove >= 0) {
      panels.erase(panels.begin() + remove);
      set_monitor_panels(panels);
    }
    ImGui::EndChild();
  }

  /// The head's pose (oi/head/orientation and oi/head/angles), small, under the Monitor's eye images (UI-SPEC 6.2;
  /// the PI, 2026-11-17: first beside the eyes, then "better in the monitor… more consistent"):
  /// the head in 3D, facing us as the eye images do, and its pitch and roll as a dot in a
  /// bullseye, side by side, with the angles. The head in the world (the setup's head step,
  /// PLUGINS-SPEC 8.12 part 4): a headset's turn from its heading at rest with its tracking's pitch
  /// and roll (the PI chose them over a gravity output); with a face camera or a chin rest, facing
  /// the screen is zero.
  [[nodiscard]] static float head_pose_height(float width) {
    const float pad = 10, gap = 10;
    const float side = (width - 2 * pad - gap) * 0.5f;
    return 2 * pad + ImGui::GetTextLineHeight() + 6 + side + 6 + ImGui::GetTextLineHeight();
  }
  void draw_head_pose(const oi::SampleRef& sample, float width) {
    oi::Output<oi::out::HeadOrientation> pose;
    std::string from;
    if (sample) {
      pose = sample->read<oi::out::HeadOrientation>();
      const auto& def = oi::out::HeadOrientation::def();
      if (const auto* e = sample->layout().entry(def.index); e && e->producer >= 0) {
        const std::string step = sample->layout().producers().at(static_cast<std::size_t>(e->producer));
        if (step == "source") {
          from = humanize(source_line());
        } else {
          std::string component = step;
          for (const auto& st : steps_in_use()) {
            if (st.id == step) component = st.component;
          }
          const oi::Json* entry = catalog_entry(component);
          from = entry ? entry->value("name", component) : component;
        }
      }
    }
    const bool good = pose.good();
    // Yaw, pitch and roll as people read them: the head's angles (oi/head/angles), from the same pose.
    double yaw = 0, pitch = 0, roll = 0;
    if (const auto angles = sample ? sample->read<oi::out::HeadAngles>() : oi::Output<oi::out::HeadAngles>{}; good && angles.good()) {
      yaw = angles->h, pitch = angles->v, roll = angles->t;
    }

    const float pad = 10, gap = 10;
    const float height = head_pose_height(width);
    const ImVec2 o = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(width, height));
    const bool hovered = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(o, ImVec2(o.x + width, o.y + height), col::kPanel, 6);
    dl->PushClipRect(o, ImVec2(o.x + width, o.y + height), true);
    // Its title, and what measures it.
    const float line = ImGui::GetTextLineHeight();
    dl->AddText(ImVec2(o.x + pad, o.y + pad), col::kText, "Head");
    if (!from.empty()) {
      ImFont* small = ui::fonts().small;
      ImGui::PushFont(small);
      const float fs = ImGui::GetFontSize();
      ImGui::PopFont();
      const float x = o.x + pad + ImGui::CalcTextSize("Head").x + 8;
      dl->AddText(small, fs, ImVec2(x, o.y + pad + (line - fs) * 0.5f), col::kTextDim, ("from " + from).c_str());
    }
    const float side = (width - 2 * pad - gap) * 0.5f;
    const ImVec2 a(o.x + pad, o.y + pad + line + 6);  // the head
    const ImVec2 b(a.x + side + gap, a.y);              // the bullseye

    // The head in 3D: its axes x forward, y to its right, z down (SPEC 9.2), turned by the pose, seen
    // from in front, 30° to its right and 10° above (its left on our right, as the eye images; low,
    // so chin up reads as up), with a little perspective.
    {
      const ImVec2 c(a.x + side * 0.5f, a.y + side * 0.45f);
      const float R = side * 0.30f;
      const oi::Quaternion q = good ? pose->quaternion : oi::Quaternion{.w = 1, .x = 0, .y = 0, .z = 0};
      auto turn = [&](double x, double y, double z) {  // v' = q v q*, for a unit quaternion
        const double tx = 2 * (q.y * z - q.z * y), ty = 2 * (q.z * x - q.x * z), tz = 2 * (q.x * y - q.y * x);
        return std::array<double, 3>{x + q.w * tx + (q.y * tz - q.z * ty), y + q.w * ty + (q.z * tx - q.x * tz),
                                     z + q.w * tz + (q.x * ty - q.y * tx)};
      };
      struct P {
        ImVec2 at;
        double depth;  // toward us: in front of the head's center when > 0
      };
      constexpr double kAz = 30.0 * oi::kRadPerDeg, kEl = 10.0 * oi::kRadPerDeg;
      auto view = [&](const std::array<double, 3>& v) {
        const double x1 = v[0] * std::cos(kAz) + v[1] * std::sin(kAz), y1 = v[0] * std::sin(kAz) - v[1] * std::cos(kAz);
        const double depth = x1 * std::cos(kEl) - v[2] * std::sin(kEl), up = -v[2] * std::cos(kEl) - x1 * std::sin(kEl);
        const double k = 4.0 / (4.0 - depth);  // the viewer 4 head radii away
        return P{ImVec2(c.x + static_cast<float>(y1 * k) * R, c.y - static_cast<float>(up * k) * R), depth};
      };
      auto project = [&](double x, double y, double z) { return view(turn(x, y, z)); };
      constexpr int kN = 40;
      constexpr double kTau = oi::kTwoPi;
      // A collar under it, which doesn't turn: what the head turns from.
      for (int i = 0; i < kN; ++i) {
        const double t0 = kTau * i / kN, t1 = kTau * (i + 1) / kN;
        dl->AddLine(view({0.55 * std::cos(t0), 0.95 * std::sin(t0), 1.25}).at,
                    view({0.55 * std::cos(t1), 0.95 * std::sin(t1), 1.25}).at, col::kBorder, 1.5f);
      }
      // The skull, with circles on it (front to back, round at the eyes, ear to ear), solid in
      // front, faint behind.
      dl->AddCircleFilled(c, R * 1.02f, col::kField, 40);
      const ImU32 front = good ? col::kText : col::kTextFaint, back = col::alpha(col::kTextFaint, 90);
      auto circle = [&](auto point) {
        P prev = point(0.0);
        for (int i = 1; i <= kN; ++i) {
          const P p = point(kTau * i / kN);
          const bool seen = prev.depth > -0.05 && p.depth > -0.05;
          dl->AddLine(prev.at, p.at, seen ? front : back, seen ? 1.4f : 1.0f);
          prev = p;
        }
      };
      circle([&](double t) { return project(std::cos(t), 0.0, std::sin(t)); });
      circle([&](double t) { return project(std::cos(t), std::sin(t), 0.0); });
      circle([&](double t) { return project(0.0, std::cos(t), std::sin(t)); });
      // The eyes in their colors (the left eye on the head's left, -y), and the nose.
      for (int e = 0; e < 2; ++e) {
        const P eye = project(0.86, e == 0 ? -0.36 : 0.36, -0.12);
        const ImU32 color = e == 0 ? col::kLeft : col::kRight;
        dl->AddCircleFilled(eye.at, R * 0.11f, eye.depth > 0 ? color : col::alpha(color, 70), 12);
      }
      const P nose0 = project(0.97, 0.0, 0.12), nose1 = project(1.45, 0.0, 0.22);
      dl->AddLine(nose0.at, nose1.at, nose1.depth > 0 ? col::kAccent : col::alpha(col::kAccent, 90), 2.5f);
    }
    // Pitch and roll: a dot in a bullseye, rings at 10°, 20° and 30°, as seen from in front (chin
    // up: up; right ear down: to our left, as the head beside it tips); past 30°, hollow on the edge.
    {
      const ImVec2 c(b.x + side * 0.5f, b.y + side * 0.5f);
      const float r = side * 0.46f;
      constexpr float kMost = 30.0f;
      dl->AddCircleFilled(c, r, col::kField, 48);
      for (int ring = 1; ring <= 3; ++ring) {
        dl->AddCircle(c, r * static_cast<float>(ring) / 3.0f, ring == 3 ? col::kBorder : col::alpha(col::kTextFaint, 110), 48, 1.0f);
      }
      dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col::alpha(col::kTextFaint, 110), 1.0f);
      dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), col::alpha(col::kTextFaint, 110), 1.0f);
      if (good) {
        ImVec2 d(static_cast<float>(-roll) / kMost * r, static_cast<float>(-pitch) / kMost * r);
        const float len = std::sqrt(d.x * d.x + d.y * d.y);
        const bool beyond = len > r;
        if (beyond) d = ImVec2(d.x * r / len, d.y * r / len);
        const ImVec2 p(c.x + d.x, c.y + d.y);
        if (beyond) {
          dl->AddCircle(p, 4.5f, col::kAccent, 16, 2.0f);
        } else {
          dl->AddCircleFilled(p, 4.5f, col::kAccent, 16);
        }
      }
    }
    // The angles.
    {
      char text[96];
      if (good) {
        std::snprintf(text, sizeof text, "Yaw %+.0f°  Pitch %+.0f°  Roll %+.0f°", yaw, pitch, roll);
      } else {
        std::snprintf(text, sizeof text, "%s", sample ? "Not measured" : "Not tracking");
      }
      ImFont* small = ui::fonts().small;
      ImGui::PushFont(small);
      const float fs = ImGui::GetFontSize();
      ImGui::PopFont();
      dl->AddText(small, fs, ImVec2(o.x + pad, a.y + side + 6), good ? col::kTextDim : col::kTextFaint, text);
    }
    dl->PopClipRect();
    if (hovered) {
      ui::tooltip("The head as it's turned, seen from in front (its left on your right, as the eye images), and its "
                  "pitch and roll in the bullseye: chin up is up, right ear down is to the left; rings at 10, 20 and "
                  "30°.\nThe head in the world, from %s: a headset's turn from its heading at rest, with its "
                  "tracking's pitch and roll; with a face camera or a chin rest, facing the screen squarely is zero.",
                  from.empty() ? "what measures it" : from.c_str());
    }
  }

  /// The width of the camera thumbnails' column in Monitor and Calibrate.
  static float thumbs_width(float avail_x) { return std::clamp(avail_x * 0.2f, 200.0f, 300.0f); }

  /// Each camera's image, small, with what was found on it: a column `width` wide (0: the rest of
  /// the row) and `height` high (0: the rest), in two or three columns when one doesn't fit its height (three cameras per eye).
  /// Click one to open Eyes.
  void draw_camera_thumbs(const std::vector<oi::FrameRef>& frames, const oi::SampleRef& sample, float width = 0,
                          float height = 0) {
    if (textures_.size() < frames.size()) textures_.resize(frames.size());
    std::vector<std::size_t> shown;
    for (std::size_t c = 0; c < frames.size(); ++c) {
      if (frames[c]) shown.push_back(c);
    }
    // The room: the column, or the height given (then no taller than the images need, so what's
    // under them sits right under them).
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const ImVec2 avail(width > 0 ? width : room.x, height > 0 ? height : room.y);
    const float gap = ImGui::GetStyle().ItemSpacing.y * 2;
    // The fewest columns (at most three) that fit the height; images keep their aspect.
    auto width_for = [&](int cols) { return (avail.x - gap * static_cast<float>(cols - 1)) / static_cast<float>(cols); };
    auto height_for = [&](int cols) {
      const float w = width_for(cols);
      float total = 0;
      for (std::size_t k = 0; k < shown.size(); k += static_cast<std::size_t>(cols)) {
        float row = 0;
        for (std::size_t m = k; m < std::min(shown.size(), k + static_cast<std::size_t>(cols)); ++m) {
          const oi::Frame& f = *frames[shown[m]];
          row = std::max(row, static_cast<float>(f.height()) * w / static_cast<float>(f.width()));
        }
        total += row + gap;
      }
      return total;
    };
    int cols = 1;
    while (cols < 3 && cols < static_cast<int>(shown.size()) && height_for(cols) > avail.y) ++cols;
    const float w = width_for(cols);
    ImGui::BeginChild("##thumbs", ImVec2(width, height > 0 ? std::min(height, height_for(cols)) : 0));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    float row_y = origin.y, row_h = 0;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    for (std::size_t k = 0; k < shown.size(); ++k) {
      const std::size_t c = shown[k];
      const int col_i = static_cast<int>(k % static_cast<std::size_t>(cols));
      if (col_i == 0 && k > 0) {
        row_y += row_h + gap;
        row_h = 0;
      }
      const oi::Frame& f = *frames[c];
      textures_[c].update(f);
      const float scale = w / static_cast<float>(f.width());
      const ImVec2 sz(w, static_cast<float>(f.height()) * scale);
      row_h = std::max(row_h, sz.y);
      const ImVec2 p0(origin.x + static_cast<float>(col_i) * (w + gap), row_y);
      ImGui::SetCursorScreenPos(p0);
      ImGui::PushID(static_cast<int>(c));
      if (ImGui::InvisibleButton("##thumb", sz)) view_ = View::Eyes;
      const bool hovered = ImGui::IsItemHovered();
      ImGui::PopID();
      dl->AddImageRounded(textures_[c].im(), p0, ImVec2(p0.x + sz.x, p0.y + sz.y), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, 6);
      if (sample) {
        // The steps' marks (UI-SPEC 8.2): the frame's on this camera (a face), then each view's.
        ImageMap map = crop_map(p0, scale, f.info().roi);
        map.notes = false;  // too small
        dl->PushClipRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), true);
        draw_frame_overlays(dl, map, *sample, static_cast<int>(c));
        for (int v = 0; v < sample->layout().view_count(); ++v) {
          const EyeOutputs er = view_outputs(*sample, sample->layout().view_eye(v), v);
          if (er.tracked && er.camera == static_cast<int>(c)) draw_step_overlays(dl, map, *sample, v);
        }
        dl->PopClipRect();
      }
      draw_scale_bar(dl, p0, ImVec2(p0.x + sz.x, p0.y + sz.y), scale, -1, static_cast<int>(c),
                     crop_map(p0, scale, f.info().roi).to_screen);
      // What the camera sees, as the Cameras and Eyes views label it (the PI, 2026-11-17).
      const oi::Value sees = value_of(oi::camera_sees_path(static_cast<int>(c)));
      if (std::holds_alternative<std::string>(sees)) {
        std::string what = std::get<std::string>(sees);
        const ImU32 dot = what == "left eye" ? col::kLeft : what == "right eye" ? col::kRight : what == "both eyes" ? col::kBoth : 0;
        if (!what.empty()) what[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])));
        chip(ImVec2(p0.x + 8, p0.y + 8), what.c_str(), dot);
      }
      if (hovered) {
        dl->AddRect(p0, ImVec2(p0.x + sz.x, p0.y + sz.y), col::kAccent, 6, 0, 2);
        ui::tooltip("Open Eyes");
      }
    }
    // The content's extent, for scrolling when even three columns don't fit.
    ImGui::SetCursorScreenPos(ImVec2(origin.x, row_y + row_h));
    ImGui::Dummy(ImVec2(0, 0));
    ImGui::EndChild();
  }

  /// A small control in a panel's header (an axis's Range, Zero, zoom): a word in a pill, lit when on.
  static bool mini_button(const char* id, const char* text, bool on, float h) {
    ImFont* font = ui::fonts().small;
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float fs = ImGui::GetFontSize();
    ImGui::PopFont();
    const float w = mini_width(text);
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushID(id);
    const bool clicked = ImGui::InvisibleButton("##m", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), on ? col::alpha(col::kAccent, 45) : hovered ? col::kFieldHover : col::kField,
                      h * 0.5f);
    dl->AddText(font, fs, ImVec2(a.x + (w - ts.x) * 0.5f, a.y + (h - ts.y) * 0.5f),
                on ? col::kAccent : hovered ? col::kText : col::kTextDim, text);
    return clicked;
  }
  static float mini_width(const char* text) {
    ImGui::PushFont(ui::fonts().small);
    const float w = ImGui::CalcTextSize(text).x + 14;
    ImGui::PopFont();
    return std::max(w, 22.0f);
  }

  /// A key entry, small: a short stroke in the line's color and its name; a click hides or shows it.
  static bool legend_toggle(const char* label, ImU32 c, bool on) {
    ImFont* font = ui::fonts().small;
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float fs = ImGui::GetFontSize();
    ImGui::PopFont();
    const float h = ImGui::GetTextLineHeight();  // the panel header's row
    const ImVec2 a = ImGui::GetCursorScreenPos();
    ImGui::PushID(label);
    const bool clicked = ImGui::InvisibleButton("##t", ImVec2(legend_toggle_width(label), h));
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float mid = a.y + h * 0.5f;
    dl->AddLine(ImVec2(a.x, mid), ImVec2(a.x + 12, mid), on ? c : col::kTextFaint, 2.5f);
    dl->AddText(font, fs, ImVec2(a.x + 17, mid - ts.y * 0.5f), hovered ? col::kText : on ? col::kTextDim : col::kTextFaint,
                label);
    if (hovered) ui::tooltip(on ? "Click to hide, on every panel" : "Click to show, on every panel");
    return clicked;
  }
  static float legend_toggle_width(const char* label) {
    ImGui::PushFont(ui::fonts().small);
    const float w = ImGui::CalcTextSize(label).x + 17;
    ImGui::PopFont();
    return w;
  }

  // ---- Shared drawing ----

  /// A small dark label over an image, with an optional colored dot.
  static ImVec2 chip_size(const char* text, ImU32 dot, ImFont* font = nullptr) {
    if (!font) font = ui::fonts().small;
    ImGui::PushFont(font);
    const ImVec2 ts = ImGui::CalcTextSize(text);
    ImGui::PopFont();
    return ImVec2(ts.x + (dot ? 14.0f : 0.0f) + 16, ts.y + 8);
  }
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

  /// The tracking result over an image whose top-left pixel is `origin` (full-sensor coordinates).
  /// How an image is drawn on the screen: where an image point (sensor px) goes, how many screen px
  /// an image px is, and how far the image is turned (a resampled view's square).
  struct ImageMap {
    std::function<ImVec2(double, double)> to_screen;
    float scale = 1.0f;
    float rotation = 0.0f;  ///< Radians: an image direction's angle on the screen, minus its own.
    ImVec2 corner;          ///< The image's top left on the screen: where "not found" is said.
    bool notes = true;      ///< Say what isn't found ("Pupil not found"): not on small thumbnails.
    float note_y = 40;      ///< Where the next note goes, under the image's label.
  };
  /// A plain image: the region `origin` of the sensor, `scale` screen px per px, from p0.
  static ImageMap crop_map(ImVec2 p0, float scale, const oi::Rect& origin) {
    ImageMap m;
    m.to_screen = [p0, scale, origin](double x, double y) {
      // +0.5: pixel centers are at integer coordinates (spec 9.1).
      return ImVec2(p0.x + static_cast<float>((x - origin.x + 0.5) * scale), p0.y + static_cast<float>((y - origin.y + 0.5) * scale));
    };
    m.scale = scale;
    m.corner = p0;
    return m;
  }

  /// What the steps in use draw on a view's image all the time (UI-SPEC 8.2, PLUGINS-SPEC 10): each
  /// step's overlay marks on its eyes' outputs, in the order the steps run, one over the other, read
  /// from the sample by their outputs' and fields' names: the app names no output.
  void draw_step_overlays(ImDrawList* dl, ImageMap& map, const oi::SampleBlock& sample, int view) {
    const auto hidden = overlay_list("hidden");
    for (const auto& st : steps_in_use()) {
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("overlay")) continue;
      for (const auto& m : (*e)["overlay"]) {
        if (std::find(hidden.begin(), hidden.end(), overlay_key(st.id, m)) == hidden.end()) draw_mark(dl, map, sample, view, -1, m);
      }
    }
  }
  /// The same for the whole frame's outputs on camera `camera`'s image (a face).
  void draw_frame_overlays(ImDrawList* dl, ImageMap& map, const oi::SampleBlock& sample, int camera) {
    const auto hidden = overlay_list("hidden");
    for (const auto& st : steps_in_use()) {
      const oi::Json* e = catalog_entry(st.component);
      if (!e || !e->contains("overlay")) continue;
      for (const auto& m : (*e)["overlay"]) {
        if (std::find(hidden.begin(), hidden.end(), overlay_key(st.id, m)) == hidden.end()) draw_mark(dl, map, sample, -1, camera, m);
      }
    }
  }

  /// One mark: for a view (`view` ≥ 0, its eye's outputs) or for a camera's image (`camera` ≥ 0, the
  /// frame's outputs on it).
  void draw_mark(ImDrawList* dl, ImageMap& map, const oi::SampleBlock& sample, int view, int camera, const oi::Json& m) {
    const oi::OutputDef* def = oi::OutputCatalog::instance().find(m.value("output", ""));
    if (!def || (def->scope == oi::Scope::Frame) != (view < 0)) return;
    const auto value = oi::read_output_of_view(sample, m.value("output", ""), view, false);
    if (!value) return;  // no step in use gives it
    auto number_of = [&](const std::string& name) {
      const oi::FieldDef* nf = name.empty() ? nullptr : oi::find_field(*def, name);
      double d = oi::kNaN;
      if (nf && nf->type == oi::FieldType::Number) std::memcpy(&d, value->data + nf->offset, sizeof d);
      return d;
    };
    if (view < 0) {
      // A frame's output: on the camera its field names, else the first.
      const double c = m.contains("camera") ? number_of(m.value("camera", "")) : 0.0;
      if (std::isnan(c) || static_cast<int>(c) != camera) return;
    }
    if (value->status != oi::Status::Good) {
      const std::string missing = m.value("missing", "");
      if (map.notes && !missing.empty()) {
        chip(ImVec2(map.corner.x + 10, map.corner.y + map.note_y), missing.c_str(), col::kWarn);
        map.note_y += 30;
      }
      return;
    }
    if (m.value("mark", "") == "eye") {
      draw_eye_mark(dl, map, sample, view, *def, value->data, m);
      return;
    }
    const oi::FieldDef* list = nullptr;
    const oi::FieldDef* f = oi::find_field(*def, m.value("field", ""), &list);
    if (!f) return;
    const std::string kind = m.value("mark", "spot");
    std::string label = m.value("label", "");
    if (m.contains("value")) {
      const double v = number_of(m.value("value", ""));
      const oi::FieldDef* vf = oi::find_field(*def, m.value("value", ""));
      const bool degrees = vf && vf->units == "deg";
      char b[32];
      std::snprintf(b, sizeof b, degrees ? "%s%.1f°" : "%s%.2f", label.empty() ? "" : " ", v);
      if (!std::isnan(v)) label += b;
    }
    ImU32 color = IM_COL32_WHITE;
    if (const std::string c = m.value("color", ""); c.size() == 9 && c[0] == '#') {
      const auto v = static_cast<std::uint32_t>(std::stoul(c.substr(1), nullptr, 16));
      color = IM_COL32((v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    }
    const ImU32 shadow = IM_COL32(0, 0, 0, 110);
    auto point_at = [](const std::byte* base, const oi::FieldDef& fd) {
      oi::Point p;
      std::memcpy(&p, base + fd.offset, sizeof p);
      return p;
    };
    auto double_at = [](const std::byte* base, const oi::FieldDef& fd) {
      double d = oi::kNaN;
      std::memcpy(&d, base + fd.offset, sizeof d);
      return d;
    };
    auto text_beside = [&](ImVec2 at) {
      if (label.empty()) return;
      const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
      dl->AddText(ImVec2(at.x + 1, at.y - ts.y * 0.5f + 1), shadow, label.c_str());
      dl->AddText(ImVec2(at.x, at.y - ts.y * 0.5f), color, label.c_str());
    };
    // A spot's size field says a diameter in px, or an area in px² (the glints'): the diameter of the disk with that area.
    auto diameter_of = [](const oi::FieldDef* fd, double v) { return fd && fd->units == "px²" ? 2.0 * std::sqrt(v / std::numbers::pi) : v; };
    // A spot: a ring the reflection's size (at least a few px), and its label beside it.
    auto spot = [&](oi::Point p, double diameter) {
      if (std::isnan(p.x) || std::isnan(p.y)) return;
      const ImVec2 c = map.to_screen(p.x, p.y);
      const float r = std::max(4.0f, static_cast<float>((std::isnan(diameter) ? 0.0 : diameter) * map.scale * 0.5 + 3.0));
      dl->AddCircle(c, r, color, 0, 1.5f);
      text_beside(ImVec2(c.x + r + 2, c.y));
    };
    auto closed = [&](const std::vector<ImVec2>& pts) {
      if (pts.size() < 2) return;
      dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), color, ImDrawFlags_Closed, 1.5f);  // no dark outline round it (the PI, 2026-11-30: the lids)
      // Its label above its first point, as a chip (a face's score).
      if (!label.empty()) chip(ImVec2(pts[0].x, pts[0].y - 30), label.c_str(), color);
    };
    if (list) {
      // Each item of a list (the glints).
      const oi::FieldDef* size_list = nullptr;
      const oi::FieldDef* item_size = m.contains("size") ? oi::find_field(*def, m.value("size", ""), &size_list) : nullptr;
      if (size_list != list) item_size = nullptr;
      std::int32_t count = 0;
      std::memcpy(&count, value->data + list->offset + list->count_offset, sizeof count);
      for (int i = 0; i < std::min<int>(count, list->capacity); ++i) {
        const std::byte* item = value->data + list->offset + list->data_offset + static_cast<std::size_t>(i) * list->item_size;
        spot(point_at(item, *f), item_size ? diameter_of(item_size, double_at(item, *item_size)) : oi::kNaN);
      }
      return;
    }
    if (kind == "spot" && f->type == oi::FieldType::Polygon) {
      // A spot at each point of a polygon (torsion's wedges), its size from the same place of the
      // mark's vector field when it names one; unset points none.
      std::int32_t n = 0;
      std::memcpy(&n, value->data + f->offset + f->count_offset, sizeof n);
      n = std::clamp<std::int32_t>(n, 0, f->capacity);
      std::vector<oi::Point> points(static_cast<std::size_t>(n));
      std::memcpy(points.data(), value->data + f->offset + f->data_offset, sizeof(oi::Point) * points.size());
      const oi::FieldDef* sf = m.contains("size") ? oi::find_field(*def, m.value("size", "")) : nullptr;
      std::vector<float> sizes;
      if (sf && sf->type == oi::FieldType::Vector) {
        std::int32_t k = 0;
        std::memcpy(&k, value->data + sf->offset + sf->count_offset, sizeof k);
        sizes.resize(static_cast<std::size_t>(std::clamp<std::int32_t>(k, 0, sf->capacity)));
        std::memcpy(sizes.data(), value->data + sf->offset + sf->data_offset, sizeof(float) * sizes.size());
      }
      for (std::size_t i = 0; i < points.size(); ++i) spot(points[i], i < sizes.size() ? sizes[i] : oi::kNaN);
      return;
    }
    if (kind == "spot") {
      spot(point_at(value->data, *f), diameter_of(m.contains("size") ? oi::find_field(*def, m.value("size", "")) : nullptr, number_of(m.value("size", ""))));
    } else if (kind == "cross") {
      const oi::Point p = point_at(value->data, *f);
      if (std::isnan(p.x) || std::isnan(p.y)) return;
      const ImVec2 c = map.to_screen(p.x, p.y);
      dl->AddLine(ImVec2(c.x - 7, c.y), ImVec2(c.x + 7, c.y), color, 1.5f);
      dl->AddLine(ImVec2(c.x, c.y - 7), ImVec2(c.x, c.y + 7), color, 1.5f);
      text_beside(ImVec2(c.x + 10, c.y));
    } else if (kind == "contour" && f->type == oi::FieldType::Radial) {
      // The radial outline around its origin: radius i at 2π i / n, gaps where unseen, and dots on
      // the unseen angles, at the mean of the seen radii.
      const oi::Point o = point_at(value->data, *f);
      std::int32_t n = 0;
      std::memcpy(&n, value->data + f->offset + f->count_offset, sizeof n);
      n = std::clamp<std::int32_t>(n, 0, f->capacity);
      if (n <= 0) return;
      std::vector<float> radii(static_cast<std::size_t>(n));
      std::memcpy(radii.data(), value->data + f->offset + f->data_offset, sizeof(float) * radii.size());
      auto angle = [n](int i) { return oi::kTwoPi * i / n; };
      double sum = 0;
      int seen = 0;
      for (int pass = 0; pass < 2; ++pass) {
        for (int i = 0; i < n; ++i) {
          const int j = (i + 1) % n;
          const float ri = radii[static_cast<std::size_t>(i)], rj = radii[static_cast<std::size_t>(j)];
          if (pass == 0 && !std::isnan(ri)) {
            sum += ri;
            ++seen;
          }
          if (std::isnan(ri) || std::isnan(rj)) continue;
          dl->AddLine(map.to_screen(o.x + ri * std::cos(angle(i)), o.y + ri * std::sin(angle(i))),
                      map.to_screen(o.x + rj * std::cos(angle(j)), o.y + rj * std::sin(angle(j))), pass == 0 ? shadow : color,
                      pass == 0 ? 4.0f : 2.0f);
        }
      }
      if (seen == 0) return;
      const double r = sum / seen;
      // Small and faint (the PI, 2026-11-17: they were too salient): a hint, not a mark.
      const ImU32 unseen = IM_COL32(248, 113, 113, 160);
      for (int i = 0; i < n; ++i) {
        if (!std::isnan(radii[static_cast<std::size_t>(i)])) continue;
        dl->AddCircleFilled(map.to_screen(o.x + r * std::cos(angle(i)), o.y + r * std::sin(angle(i))), 1.2f, unseen);
      }
    } else if (kind == "shape" && f->type == oi::FieldType::Point) {
      // The fitted pupil shape (oi/pupil/shape): r(θ) = radius + Σ (cosines cos kθ + sines sin kθ), orders 2 up, drawn closed about its center.
      const oi::Point o = point_at(value->data, *f);
      const double r0 = number_of(m.value("size", ""));
      auto terms_of = [&](const std::string& name) {
        std::vector<float> t;
        const oi::FieldDef* vf = name.empty() ? nullptr : oi::find_field(*def, name);
        if (!vf || vf->type != oi::FieldType::Vector) return t;
        std::int32_t k = 0;
        std::memcpy(&k, value->data + vf->offset + vf->count_offset, sizeof k);
        t.resize(static_cast<std::size_t>(std::clamp<std::int32_t>(k, 0, vf->capacity)));
        std::memcpy(t.data(), value->data + vf->offset + vf->data_offset, sizeof(float) * t.size());
        return t;
      };
      const std::vector<float> ca = terms_of(m.value("cosines", "")), sa = terms_of(m.value("sines", ""));
      if (std::isnan(o.x) || std::isnan(o.y) || std::isnan(r0)) return;
      constexpr int kAngles = 96;
      std::vector<ImVec2> pts;
      for (int i = 0; i < kAngles; ++i) {
        const double t = oi::kTwoPi * i / kAngles;
        double r = r0;
        for (std::size_t k = 0; k < std::min(ca.size(), sa.size()); ++k) {
          const double order = static_cast<double>(k + 2);
          r += ca[k] * std::cos(order * t) + sa[k] * std::sin(order * t);
        }
        pts.push_back(map.to_screen(o.x + r * std::cos(t), o.y + r * std::sin(t)));
      }
      // A line of its own, thicker than an outline's: it lies on the contour's dots, which it would hide in.
      dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), IM_COL32(0, 0, 0, 140), ImDrawFlags_Closed, 5.0f);
      dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), color, ImDrawFlags_Closed, 2.5f);
    } else if (kind == "ellipse" && f->type == oi::FieldType::Ellipse) {
      oi::Ellipse el;
      std::memcpy(&el, value->data + f->offset, sizeof el);
      if (std::isnan(el.center.x) || std::isnan(el.major) || std::isnan(el.minor)) return;
      const float rot = static_cast<float>((std::isnan(el.angle) ? 0.0 : el.angle) * oi::kRadPerDeg) + map.rotation;
      const ImVec2 radius(static_cast<float>(el.major * 0.5 * map.scale), static_cast<float>(el.minor * 0.5 * map.scale));
      const ImVec2 c = map.to_screen(el.center.x, el.center.y);
      dl->AddEllipse(c, radius, shadow, rot, 0, 4.0f);
      dl->AddEllipse(c, radius, color, rot, 0, 2.0f);
    } else if (kind == "outline" && f->type == oi::FieldType::Polygon) {
      std::int32_t n = 0;
      std::memcpy(&n, value->data + f->offset + f->count_offset, sizeof n);
      n = std::clamp<std::int32_t>(n, 0, f->capacity);
      if (n < 3) return;
      std::vector<oi::Point> points(static_cast<std::size_t>(n));
      std::memcpy(points.data(), value->data + f->offset + f->data_offset, sizeof(oi::Point) * points.size());
      std::vector<ImVec2> pts;
      for (const auto& q : points) {
        if (!std::isnan(q.x) && !std::isnan(q.y)) pts.push_back(map.to_screen(q.x, q.y));
      }
      closed(pts);
    } else if (kind == "square" && f->type == oi::FieldType::Point) {
      const oi::Point c = point_at(value->data, *f);
      const double side = number_of(m.value("size", ""));
      const double turn = m.contains("angle") ? number_of(m.value("angle", "")) : 0.0;
      if (std::isnan(c.x) || std::isnan(side)) return;
      const oi::RotatedSquare sq{c.x, c.y, side, std::isnan(turn) ? 0.0 : turn * oi::kRadPerDeg};  // the field is in degrees
      std::vector<ImVec2> pts;
      for (const auto& k : {std::pair{-0.5, -0.5}, std::pair{0.5, -0.5}, std::pair{0.5, 0.5}, std::pair{-0.5, 0.5}}) {
        const oi::Point2 q = sq.to_image({k.first, k.second}, 1);
        pts.push_back(map.to_screen(q.x, q.y));
      }
      dl->AddPolyline(pts.data(), 4, color, ImDrawFlags_Closed, 1.0f);
    }
  }
  /// A mark's color, "#RRGGBBAA".
  static ImU32 mark_color(const oi::Json& m) {
    if (const std::string c = m.value("color", ""); c.size() == 9 && c[0] == '#') {
      const auto v = static_cast<std::uint32_t>(std::stoul(c.substr(1), nullptr, 16));
      return IM_COL32((v >> 24) & 0xFF, (v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF);
    }
    return IM_COL32_WHITE;
  }

  /// The models in effect, as calibration.list gives them, for the eye mark: made again only when
  /// they change, so their pointers stay the same from frame to frame (what oi::EyeModelOnImage
  /// compares to keep its setup).
  struct MirroredModels {
    std::shared_ptr<const oi::Json> list;  // the reply they were read from
    oi::Json values;                       // its models, compared when the reply changes
    std::map<std::string, std::shared_ptr<const oi::Model>> models;
    [[nodiscard]] std::shared_ptr<const oi::Model> get(const std::string& id) const {
      const auto it = models.find(id);
      return it == models.end() ? nullptr : it->second;
    }
  };
  const MirroredModels& mirrored_models() {
    const auto list = client_->query("calibration.list");
    if (!list || list == mirrored_.list) return mirrored_;
    mirrored_.list = list;
    oi::Json values = list->value("models", oi::Json::array());
    if (values == mirrored_.values) return mirrored_;
    mirrored_.values = std::move(values);
    mirrored_.models.clear();
    for (const auto& j : mirrored_.values) {
      auto m = std::make_shared<const oi::Model>(oi::Model::from_json(j));
      mirrored_.models[m->id] = std::move(m);
    }
    return mirrored_;
  }

  /// Where the eye model puts the reflection of each of the rig's lights in `view` this frame, worked out here from the sample and the models in effect (the eye model
  /// `model_id`, none before a calibration: the default eye; the head model): the same places the glint stage looks round (oi::GlintPlacesOnImage).
  bool glint_places_of(const oi::SampleBlock& sample, int view, const std::string& model_id, oi::GlintPlaces& out) {
    const MirroredModels& models = mirrored_models();
    const auto snap = client_->settings()->snapshot();
    return places_on_image_[view](sample, view, *snap, snap->rig_ptr(), models.get(model_id), models.get(oi::out::HeadModel::kId), out);
  }

  /// The glint search's overlay (PLUGINS-SPEC 10, kind lights): a cross where the eye model puts each light's glint, as P4's predicted place is drawn
  /// (`oi/p4/predicted`), from no output. The search radius is drawn with its setting's preview, not here.
  /// The eye mark (PLUGINS-SPEC 10): the 3D eye model on the view its gaze is from, worked out here,
  /// where it's drawn, from the models in effect and the gaze given (oi::EyeModelOnImage): nothing
  /// of it is in the sample.
  void draw_eye_mark(ImDrawList* dl, ImageMap& map, const oi::SampleBlock& sample, int view, const oi::OutputDef& def,
                     const std::byte* data, const oi::Json& m) {
    const oi::FieldDef* f = oi::find_field(def, m.value("field", ""));
    if (!f || f->type != oi::FieldType::Quaternion || view < 0) return;
    oi::Quaternion q;
    std::memcpy(&q, data + f->offset, sizeof q);
    if (std::isnan(q.w)) return;
    const MirroredModels& models = mirrored_models();
    const auto eye_model = models.get(m.value("model", ""));
    if (!eye_model) return;
    const oi::Value follow = value_of(m.value("follow", ""));
    const bool following = std::holds_alternative<bool>(follow) && std::get<bool>(follow);
    oi::EyeInImage drawn;
    if (!eyes_on_image_[view](sample, view, q, client_->settings()->snapshot()->rig_ptr(), eye_model, models.get(oi::out::HeadModel::kId), following, drawn)) {
      return;
    }
    draw_eye_model(dl, map, drawn, true, mark_color(m), m.value("step", 15.0));
  }

  /// The 3D eye model as the eye mark draws it (and Calibrate by hand, the same), in one color, fine
  /// lines with no shadow (the PI: "thinner lines without outlines and maybe more lines"); the
  /// kind's own look, the same for every step that declares it: the globe's outline; a grid fixed in
  /// the globe every `step` degrees from the limbus back, bending as the eye turns (oi::sphere_grid);
  /// the cornea's cap, its sphere's part outside the globe's, every 2 `step` in dots, each line going
  /// on from every other one of the globe's; the iris's edge, the arc the limbus hides in faint dots,
  /// as a pupil's unseen angles are. `turned` false (Calibrate by hand without a pupil): the outline
  /// alone.
  static void draw_eye_model(ImDrawList* dl, const ImageMap& map, const oi::EyeInImage& n, bool turned, ImU32 color,
                             double step) {
    const auto faded = [color](float share) {
      return (color & ~IM_COL32_A_MASK) |
             (static_cast<ImU32>(static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * share) << IM_COL32_A_SHIFT);
    };
    auto ellipse_point = [&](const oi::Ellipse& el, double t_deg) {
      const double a = (std::isnan(el.angle) ? 0.0 : el.angle) * oi::kRadPerDeg, t = t_deg * oi::kRadPerDeg;
      const double u = 0.5 * el.major * std::cos(t), v = 0.5 * el.minor * std::sin(t);
      return map.to_screen(el.center.x + u * std::cos(a) - v * std::sin(a), el.center.y + u * std::sin(a) + v * std::cos(a));
    };
    auto ellipse_arc = [&](const oi::Ellipse& el, double from, double to, ImU32 c, float width) {
      const int k = std::max(2, static_cast<int>(std::ceil(96 * (to - from) / 360.0)));
      std::vector<ImVec2> pts;
      for (int i = 0; i <= k; ++i) pts.push_back(ellipse_point(el, from + (to - from) * i / k));
      dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), c, 0, width);
    };
    if (!std::isnan(n.globe.center.x) && n.globe.major > 0) ellipse_arc(n.globe, 0.0, 360.0, faded(0.6f), 1.0f);
    if (!turned) return;
    for (const auto& line : oi::sphere_grid(n.globe_center, n.turn, n.globe_radius, n.limbus_deg, 180.0, step, 3.0, n.lens)) {
      std::vector<ImVec2> pts;
      for (const oi::Point& q : line) pts.push_back(map.to_screen(q.x, q.y));
      if (pts.size() >= 2) dl->AddPolyline(pts.data(), static_cast<int>(pts.size()), faded(0.4f), 0, 1.0f);
    }
    for (const auto& line : oi::sphere_grid(n.cornea_center, n.turn, n.cornea_radius, 0.0, n.cornea_cap_deg, 2.0 * step, 3.0,
                                            n.lens)) {
      for (const oi::Point& q : line) dl->AddCircleFilled(map.to_screen(q.x, q.y), 1.1f, faded(0.67f), 8);
    }
    // The pupil's axis from the pupil to the cornea's apex (the PI: "the center of the pupil is
    // always aligned with the tip of the cornea right? I wonder if it would look good to connect
    // them"): a point when the eye faces the camera, longer the more it turns away.
    if (!std::isnan(n.pupil.x) && !std::isnan(n.apex.x)) {
      dl->AddLine(map.to_screen(n.pupil.x, n.pupil.y), map.to_screen(n.apex.x, n.apex.y), color, 1.5f);
    }
    if (std::isnan(n.iris.center.x) || !(n.iris.major > 0)) return;
    auto in_seen = [&](double t) {
      for (int a = 0; a < n.iris_arcs; ++a) {
        const auto& arc = n.iris_seen[static_cast<std::size_t>(a)];
        if (std::fmod(std::fmod(t - arc.from, 360.0) + 360.0, 360.0) <= arc.to - arc.from) return true;
      }
      return false;
    };
    for (int a = 0; a < n.iris_arcs; ++a) {
      const auto& arc = n.iris_seen[static_cast<std::size_t>(a)];
      ellipse_arc(n.iris, arc.from, arc.to, color, 1.5f);
    }
    // The rest, hidden (behind the limbus, or past the cornea's outline): a faint dot every 6°.
    for (double t = 3.0; t < 360.0; t += 6.0) {
      if (!in_seen(t)) dl->AddCircleFilled(ellipse_point(n.iris, t), 1.2f, faded(0.6f), 8);
    }
  }



  /// Whether the playback bar under the tabs is the progress of the calibration running on the file (draw_playback): then the Calibrate row says
  /// what it is doing and holds Stop, and draws no bar of its own.
  [[nodiscard]] bool run_in_playback_bar() const { return (stats_.reprocessing || !local()) && stats_.teaching; }

  void draw_playback() {
    const float fh = ImGui::GetFrameHeight();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 1);
    const std::int64_t last = std::max<std::int64_t>(0, stats_.frame_count - 1);
    if (stats_.reprocessing || !local()) {
      // Reprocessing runs from start to end, and a remote window doesn't control playback
      // (SPEC 16.5, 16.6): how far it is, no controls.
      char label[128];
      float progress = last > 0 ? static_cast<float>(stats_.position) / static_cast<float>(last) : 0.0f;
      const oi::Json cal = stats_.teaching ? calibration_status() : oi::Json();
      if (cal.contains("window")) {
        // Through a stretch of the file, for its fixations (PLUGINS-SPEC 8.8.3) or one target
        // (SPEC 16.9): how far through it.
        const auto& w = cal["window"];
        std::snprintf(label, sizeof label, "%s: frame %lld of %lld to %lld",
                      cal.value("fixations", false) ? "Finding the subject's fixations" : "Calibrating on a stretch",
                      static_cast<long long>(stats_.position + 1), static_cast<long long>(w[0].get<std::int64_t>() + 1),
                      static_cast<long long>(w[1].get<std::int64_t>() + 1));
        progress = cal.value("progress", 0.0f);
      } else {
        std::snprintf(label, sizeof label, "%s %lld of %lld frames",
                      stats_.teaching       ? "Calibrating on the reference tracker:"
                      : stats_.reprocessing ? "Reprocessing:"
                                            : "Playing on the engine's computer:",
                      static_cast<long long>(stats_.position + 1), static_cast<long long>(last + 1));
      }
      ImGui::PushStyleColor(ImGuiCol_PlotHistogram, col::vec(col::kAccent));
      ImGui::ProgressBar(progress, ImVec2(-FLT_MIN, fh), label);
      ImGui::PopStyleColor();
      return;
    }
    if (ui::icon_button("back", Icon::StepBack, nullptr, Tone::Ghost, true, fh)) run("playback.step", {{"frames", -1}});
    if (ImGui::IsItemHovered()) ui::tooltip("Previous frame (Left arrow)");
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
    if (ImGui::IsItemHovered()) ui::tooltip("Next frame (Right arrow)");
    ImGui::SameLine(0, 12);
    // The frame shown, as a frame or a time in the file (the PI, 2026-11-23: click to switch): the
    // time is the frame over the cameras' rate.
    const std::int64_t last_frame = std::max<std::int64_t>(0, stats_.frame_count - 1);
    double rate = 0;
    if (counter_seconds_) {
      for (const auto& c : cameras()) rate = std::max(rate, c.frame_rate);
    }
    auto clock = [](double s) {
      const int m = static_cast<int>(s / 60);
      char b[32];
      std::snprintf(b, sizeof b, "%d:%05.2f", m, s - 60.0 * m);
      return std::string(b);
    };
    char counter[64];
    if (counter_seconds_ && rate > 0) {
      std::snprintf(counter, sizeof counter, "%s / %s", clock(static_cast<double>(stats_.position) / rate).c_str(),
                    clock(static_cast<double>(last_frame) / rate).c_str());
    } else {
      std::snprintf(counter, sizeof counter, "%lld / %lld", static_cast<long long>(stats_.position), static_cast<long long>(last_frame));
    }
    ImGui::PushFont(ui::fonts().mono);
    const float cw = std::max(ImGui::CalcTextSize("000000 / 000000").x, ImGui::CalcTextSize("00:00.00 / 00:00.00").x);
    ImGui::PopFont();
    const float rw = ImGui::CalcTextSize("Reprocess").x + fh + 24;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - cw - 12 - rw - 12);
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
    if (ImGui::IsItemHovered()) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
      if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) counter_seconds_ = !counter_seconds_;
      ui::tooltip("%s", counter_seconds_ ? "The time in the file (the frame over the cameras' rate). Click for frames."
                                         : "The frame shown, and the last. Click for the time.");
    }
    // The whole file again, with the settings and calibration in effect now (SPEC 16.9).
    ImGui::SameLine(0, 12);
    if (ui::icon_button("reproc-bar", Icon::StepForward, "Reprocess", Tone::Neutral, !stats_.recording, fh, rw)) {
      ask_reprocess({{"name", "reprocessed"}}, {}, true);
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
      ui::tooltip("%s", stats_.recording ? "Stop recording first."
                                         : "Track every frame once, from start to end, as fast as possible, into a new "
                                           "session, with the settings and calibration in effect now. Then back here, paused.");
    }
  }

  // ---- Status bar and details ----

  void draw_status_bar(float h) {
    const auto& s = stats_;
    ImGui::PushFont(ui::fonts().small);
    const float y = (h - ImGui::GetTextLineHeight()) * 0.5f;
    // Frames lost before tracking and recording, by cause (the engine's count, as the log's); frames the live path
    // skipped (recorded, trackable offline); frame sets tracked but not recorded.
    const std::uint64_t lost = s.frames_lost.total();
    const std::uint64_t behind = s.frames_lost.recording_behind;
    const std::uint64_t by_cameras = s.frames_lost.camera;
    const std::uint64_t other = s.frames_lost.no_free_frame;
    const std::uint64_t unpaired = s.frames_lost.unpaired;
    const std::uint64_t not_recorded = s.recording ? s.recorder.framesets_dropped : 0;
    // Red while it's still going up, amber once it has stopped for a few seconds.
    const double t_now = ImGui::GetTime();
    if (lost + not_recorded != lost_seen_) {
      if (lost + not_recorded > lost_seen_) lost_rising_until_ = t_now + 3.0;
      lost_seen_ = lost + not_recorded;
    }
    const bool rising = t_now < lost_rising_until_;
    auto item = [&](ImU32 dot, const char* text, const char* help) {
      ImGui::SetCursorPosY(y);
      ui::dot_text(dot, "%s", text);
      if (ImGui::IsItemHovered()) ui::tooltip("%s", help);
      ImGui::SameLine(0, 22);
    };
    char buf[128];
    std::snprintf(buf, sizeof buf, "Source: %s", source_line().c_str());
    item(running() ? col::kGood : col::kTextFaint, buf, "Where the images come from. Change it in Setup.");
    if (running()) {
      // A live camera gone quiet (SPEC 15.2): the tracker waits for its next frame, so say so.
      double quiet = 0;
      for (const double q : s.no_frames_s) quiet = std::max(quiet, q);
      if (quiet >= 1.0) {
        std::snprintf(buf, sizeof buf, "No frames for %.0f s", quiet);
        const std::string help = "The cameras have sent nothing for that long: one unplugged, stopped, or its driver" +
                                 (s.no_frames_hint.empty() ? std::string(".") : "; " + s.no_frames_hint + ".") +
                                 " Tracking goes on as soon as they send again.";
        item(col::kBad, buf, help.c_str());
      }
    }
    if (running()) {
      // The cameras' frame rate, as it arrives (the last second): one number when they agree, each camera's when they don't.
      {
        double lo = 0, hi = 0;
        for (std::size_t c = 0; c < s.camera_rate.size(); ++c) {
          lo = c == 0 ? s.camera_rate[c] : std::min(lo, s.camera_rate[c]);
          hi = c == 0 ? s.camera_rate[c] : std::max(hi, s.camera_rate[c]);
        }
        std::string text = "Cameras: ";
        if (s.camera_rate.empty()) {
          text += "-";
        } else if (hi - lo <= std::max(1.0, 0.01 * hi)) {
          std::snprintf(buf, sizeof buf, "%.0f Hz", hi);
          text += buf;
        } else {
          for (std::size_t c = 0; c < s.camera_rate.size(); ++c) {
            std::snprintf(buf, sizeof buf, "%s%.0f", c ? " / " : "", s.camera_rate[c]);
            text += buf;
          }
          text += " Hz";
        }
        std::string help = "Each camera's frame rate, by its own clock, over the last second (and how fast its frames reached "
                           "OpenIris: below it while OpenIris was held up, above while it caught up):";
        for (std::size_t c = 0; c < s.camera_rate.size(); ++c) {
          const double arriving = c < s.camera_arrival_rate.size() ? s.camera_arrival_rate[c] : s.camera_rate[c];
          std::snprintf(buf, sizeof buf, "\n  camera %zu: %.1f Hz (arriving at %.0f Hz)", c, s.camera_rate[c], arriving);
          help += buf;
        }
        std::snprintf(buf, sizeof buf, "\nFrame sets (a frame from every camera): %.1f Hz\nTracked live: %.0f Hz", s.frameset_rate,
                      s.live_rate);
        help += buf;
        help += "\nThe frame sets the live tracking can't keep up with are still recorded, and can be tracked offline.";
        item(hi > 0 ? col::kGood : col::kTextFaint, text.c_str(), help.c_str());
      }
      const double p999 = s.latency.p999 * 1e3;
      const ImU32 lat_col = std::isnan(p999) ? col::kTextFaint : p999 < 2 ? col::kGood : p999 < 5 ? col::kWarn : col::kBad;
      std::snprintf(buf, sizeof buf, "Latency 99.9%%: %.2f ms", p999);
      item(lat_col, buf, "Frame arrival to sample published, for 99.9% of the last 10 000 samples. Target: under 2 ms.");
      auto ull = [](std::uint64_t v) { return static_cast<unsigned long long>(v); };
      if (lost == 0) {
        item(col::kGood, "Lost: 0", "Frames lost before tracking and recording. Should stay 0.");
      } else {
        // Name the main cause.
        const std::uint64_t most = std::max({behind, by_cameras, other, unpaired});
        const char* cause = behind == most ? "recording behind" : by_cameras == most ? "by the cameras" : other == most ? "no free frame" : "unpaired";
        std::snprintf(buf, sizeof buf, "Lost: %llu (%s)", ull(lost), cause);
        // What the cameras' drivers say of theirs, where they can.
        const auto& fl = s.frames_lost;
        char drivers[300] = "";
        if (fl.camera_incomplete + fl.camera_no_buffer + fl.camera_dropped + fl.camera_overflow > 0) {
          std::snprintf(drivers, sizeof drivers,
                        "    never sent by the cameras (the USB link too slow): %llu\n"
                        "    the drivers: %llu arrived incomplete (the USB link), %llu found no free buffer or never arrived whole, "
                        "%llu dropped before OpenIris read them\n",
                        ull(fl.camera_overflow), ull(fl.camera_incomplete), ull(fl.camera_no_buffer), ull(fl.camera_dropped));
        }
        char help[900];
        std::snprintf(help, sizeof help,
                      "Frames that never reached tracking or the recording (gaps in frame_number).\n"
                      "  by the cameras (camera, cable, driver): %llu\n"
                      "%s"
                      "  no free frame, recording behind: %llu\n"
                      "  no free frame, other: %llu\n"
                      "  without a partner (a follower missed a trigger): %llu\n"
                      "Each second with losses is a `frames` entry in the log, and so in the recording's copy of it.",
                      ull(by_cameras), drivers, ull(behind), ull(other), ull(unpaired));
        item(rising ? col::kBad : col::kWarn, buf, help);
      }
      // While recording, the disk, early: these must stay in view (the bar may not fit everything).
      if (s.recording) {
        if (s.recorder.video_failed) {
          item(col::kBad, "Videos not saved",
               "The camera videos can't be written (the disk full?): the log says why. Samples and events are still saved.");
        } else if (s.recorder.queue_capacity > 0 && s.recorder.queue_depth * 4 > s.recorder.queue_capacity) {
          item(col::kBad, "Recording falling behind",
               "Frames are waiting to be written, and once the queue is full they're lost: the disk, or the "
               "computer, isn't keeping up. An internal drive, fewer cameras or a lower rate help.");
        }
        if (!std::isnan(s.disk_seconds_left)) {
          const double minutes = s.disk_seconds_left / 60;
          if (minutes >= 120) {
            std::snprintf(buf, sizeof buf, "Disk: %.0f h left", std::floor(minutes / 60));
          } else {
            std::snprintf(buf, sizeof buf, "Disk: %.0f min left", std::floor(minutes));
          }
          char disk_help[300];
          std::snprintf(disk_help, sizeof disk_help,
                        "%.1f GB free; this recording writes %.0f MB/s. It stops by itself before the disk is full, "
                        "so its files close whole (recording.keep_free_mb).",
                        s.disk_free_bytes / 1e9, s.recording_bytes_per_second / 1e6);
          item(minutes < 3 ? col::kBad : minutes < 15 ? col::kWarn : col::kTextFaint, buf, disk_help);
        }
      }
      const std::uint64_t offered = s.live_processed + s.live_skipped;
      const double skipped = offered > 0 ? 100.0 * static_cast<double>(s.live_skipped) / static_cast<double>(offered) : 0.0;
      if (skipped >= 0.5) {
        std::snprintf(buf, sizeof buf, "Live: skipping %.0f%%", skipped);
        item(col::kWarn, buf,
             "The live pipeline is slower than the cameras and tracks only the newest frames. "
             "The others are still recorded and can be tracked offline.");
      }
      if (not_recorded > 0) {
        std::snprintf(buf, sizeof buf, "Not recorded: %llu", ull(not_recorded));
        item(rising ? col::kBad : col::kWarn, buf, "Frame sets tracked live but not saved: the recording's queue was full.");
      }
      std::snprintf(buf, sizeof buf, "Pipeline: %.2f ms", s.process_time_median * 1e3);
      item(col::kTextFaint, buf, "Median processing time per frame set (both eyes).");
      // How far the head has moved against its cameras since the eye model's calibration (the slip,
      // PLUGINS-SPEC 8.12, parts 2b and 4), when the slip step measures it: amber beyond its range.
      if (const oi::SampleRef sample = client_->display().sample) {
        if (const auto m = sample->read<oi::out::HeadSlip>(); m.good()) {
          // How far is too far: the slip step's range setting against the farthest eye's move (the output carries neither).
          const bool beyond = m->moved > number("pipeline.head.slip.range");
          const oi::Value follow = value_of("calibration.gaze.eye_model.follow_head");
          const bool following = !std::holds_alternative<bool>(follow) || std::get<bool>(follow);
          // The rig says which moved (the eyes' cameras' fixed_to): the head in front of cameras on
          // the world, or cameras on the head slipping on it.
          const bool slipped = oi::cameras_on_head(eyes_on_world());
          std::snprintf(buf, sizeof buf, "%s %.1f mm%s", slipped ? "Cameras slipped" : "Head moved", m->moved,
                        beyond ? ": calibrate again" : "");
          char help[600];
          std::snprintf(help, sizeof help,
                        "Since the 3D eye model's calibration, from where each eye's center is in its image, %s: %.1f "
                        "mm %s, %.1f mm %s, rolled %+.1f°; the eye that moved most, %.1f mm. %s%s%s",
                        slipped ? "the eyes against the cameras (they're fixed to the head: goggles or a headset "
                                  "slipping on it)"
                                : "the head (the cameras are fixed to the world)",
                        std::abs(m->left), m->left >= 0 ? "left" : "right", std::abs(m->up), m->up >= 0 ? "up" : "down",
                        m->roll, m->moved,
                        following ? "Gaze follows it."
                                  : "Following is off (calibration.gaze.eye_model.follow_head): gaze doesn't follow it.",
                        slipped ? " The eyes didn't move against the screen." : "",
                        beyond ? " Beyond the range set (pipeline.head.slip.range): calibrating again is "
                                 "better."
                               : "");
          item(beyond ? col::kWarn : col::kTextFaint, buf, help);
        }
      }
    }
    if (s.recording) {
      const double ratio =
          s.recorder.stored_bytes ? static_cast<double>(s.recorder.raw_bytes) / static_cast<double>(s.recorder.stored_bytes) : 0;
      char help[300];
      std::snprintf(help, sizeof help, "%llu frame sets recorded (%.1fx compression), in\n%s",
                    static_cast<unsigned long long>(s.recorder.framesets_written), ratio, s.recording_folder.c_str());
      std::snprintf(buf, sizeof buf, "Recorded %llu", static_cast<unsigned long long>(s.recorder.framesets_written));
      item(col::kRecord, buf, help);
    }
    if (json_rpc_open()) {
      const std::size_t clients = remote_clients();
      std::snprintf(buf, sizeof buf, "%zu remote client%s", clients, clients == 1 ? "" : "s");
      item(clients > 0 ? col::kAccent : col::kTextFaint, buf, "Programs connected through JSON-RPC. See Details.");
    }
    if (log_has_new_error()) {
      ImGui::SetCursorPosY(y);
      ui::dot_text(col::kBad, "Error · see the log");
      if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::tooltip("%s\nClick to open the log.", log_newest_error_.c_str());
      }
      if (ImGui::IsItemClicked()) show_log_ = true;
      ImGui::SameLine(0, 22);
    }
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

  /// The platform this build runs on, for bug reports: "macOS arm64".
  static std::string platform_text() {
#if defined(__APPLE__)
    std::string os = "macOS";
#elif defined(_WIN32)
    std::string os = "Windows";
#elif defined(__linux__)
    std::string os = "Linux";
#else
    std::string os = "unknown system";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    return os + " arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return os + " x86-64";
#else
    return os;
#endif
  }

  /// About (☰ menu, SPEC 5.1): the version and the exact build, with Copy for bug reports. The
  /// same build id is in every recording's sidecar, the log's first line and remote.hello.
  void draw_about_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(520, 0), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.35f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("About OpenIris 2", &show_about_,
                     ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoResize)) {
      ImGui::PushFont(ui::fonts().large);
      ImGui::Text("OpenIris 2  %s", std::string(oi::version()).c_str());
      ImGui::PopFont();
      ImGui::Spacing();
      const std::string build = oi::build_id();
      const std::string commit(oi::git_commit());
      // The engine's plugins (PLUGINS-SPEC 17): the ones loaded, and the ones found that didn't
      // load, with why (the engine's, which with --connect is on another computer).
      std::string plugins;
      std::vector<std::string> not_loaded;
      if (const auto engine = client_->query("engine.describe"); engine && engine->contains("plugins")) {
        for (const auto& m : engine->at("plugins")) {
          const std::string status = m.value("status", "");
          const std::string name = m.value("name", "");
          if (status == "loaded" || status == "built in") {
            plugins += (plugins.empty() ? "" : ", ") + name + " " + m.value("version", "");
          } else if (status == "refused" || status == "failed") {
            not_loaded.push_back(name + " didn't load: " + m.value("reason", ""));
          }
        }
      }
      if (plugins.empty()) plugins = "none";
      if (ImGui::BeginTable("##about", 2, ImGuiTableFlags_SizingFixedFit)) {
        auto row = [](const char* name, const std::string& value) {
          ImGui::TableNextRow();
          ImGui::TableNextColumn();
          ImGui::TextColored(col::vec(col::kTextDim), "%s", name);
          ImGui::TableNextColumn();
          ImGui::TextUnformatted(value.c_str());
        };
        row("Build", build);
        row("Built", std::string(oi::built_time()));
        row("Commit", commit.empty() ? std::string("unknown (built without git)") : commit);
        row("Runs on", platform_text());
        row("Plugins", plugins);
        const fs::path log = oi::log_path();
        if (!log.empty()) row("Log", log.filename().string());
        ImGui::EndTable();
      }
      for (const auto& line : not_loaded) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ui::dot_text(col::kWarn, "%s", line.c_str());
        ImGui::PopTextWrapPos();
      }
      if (oi::built_dirty()) {
        ImGui::Spacing();
        ImGui::PushTextWrapPos(0);
        ui::dot_text(col::kWarn, "Built with changes that weren't committed: the commit alone doesn't say what this code is.");
        ImGui::PopTextWrapPos();
      }
      ImGui::Spacing();
      ImGui::PushTextWrapPos(0);
      ui::caption("The same build is written into every recording, the log's first line and what remote clients see, so "
                  "any dataset can be traced to the code that made it.");
      ImGui::PopTextWrapPos();
      ImGui::Spacing();
      if (ui::icon_button("copybuild", Icon::None, "Copy", Tone::Primary)) {
        const std::string text = "OpenIris 2 " + build + " (" + platform_text() + "; plugins: " + plugins + ")";
        ImGui::SetClipboardText(text.c_str());
        notify("Copied: " + text);
      }
      if (ImGui::IsItemHovered()) ui::tooltip("Copies \"OpenIris 2 %s (%s)\", for a bug report.", build.c_str(), platform_text().c_str());
    }
    ImGui::End();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
  }

  void draw_details_window() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(580, 480), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x - 600, vp->WorkPos.y + vp->WorkSize.y - 520),
                            ImGuiCond_FirstUseEver);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, col::kCard);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1);
    if (ImGui::Begin("Details", &show_details_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
      const auto& s = stats_;
      if (ImGui::BeginTabBar("##det")) {
        if (ImGui::BeginTabItem("Engine")) {
          std::uint64_t grabbed = 0;
          for (auto g : s.grabbed) grabbed += g;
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
            row("Frames lost", "%llu", ull(s.frames_lost.total()));
            row("  by the cameras", "%llu", ull(s.frames_lost.camera));
            if (s.frames_lost.camera_incomplete + s.frames_lost.camera_no_buffer + s.frames_lost.camera_dropped +
                    s.frames_lost.camera_overflow > 0) {
              row("    never sent by the camera", "%llu", ull(s.frames_lost.camera_overflow));
              row("    arrived incomplete", "%llu", ull(s.frames_lost.camera_incomplete));
              row("    no free driver buffer", "%llu", ull(s.frames_lost.camera_no_buffer));
              row("    dropped before read", "%llu", ull(s.frames_lost.camera_dropped));
            }
            row("  recording behind", "%llu", ull(s.frames_lost.recording_behind));
            row("  no free frame, other", "%llu", ull(s.frames_lost.no_free_frame));
            row("  without a partner", "%llu", ull(s.frames_lost.unpaired));
            row("Live skipped", "%llu", ull(s.live_skipped));
            row("Frame pool", "%zu / %zu in use", s.pool_in_use, s.pool_capacity);
            row("Waits for a free frame", "%llu", ull(s.pool_exhausted));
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
        const ImGuiTabItemFlags timing_flags = select_timing_tab_ ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        select_timing_tab_ = false;
        if (ImGui::BeginTabItem("Timing", nullptr, timing_flags)) {
          draw_step_timing();
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Connections")) {
          ui::caption("Other programs (MATLAB, Python, stimulus software) can control OpenIris and read samples here.");
          if (ImGui::BeginTable("ep", 2, ImGuiTableFlags_SizingStretchProp)) {
            const auto engine = client_->query("engine.describe");
            for (const auto& e : engine->at("endpoints")) {
              ImGui::TableNextColumn();
              ui::dot_text(e.value("ok", false) ? col::kGood : col::kTextFaint, "%s", e.value("name", "").c_str());
              ImGui::TableNextColumn();
              ImGui::PushFont(ui::fonts().mono);
              ImGui::TextColored(col::vec(col::kTextDim), "%s", e.value("address", "").c_str());
              ImGui::PopFont();
            }
            ImGui::EndTable();
          }
          if (json_rpc_open()) {
            const std::size_t clients = remote_clients();
            ui::caption("%zu client%s connected.", clients, clients == 1 ? "" : "s");
          }
          ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Events")) {
          const auto events = client_->recent_events();
          ImGui::BeginChild("evlog");
          ImGui::PushFont(ui::fonts().mono);
          for (auto it = events.rbegin(); it != events.rend() && it - events.rbegin() < 200; ++it) {
            ImGui::TextColored(col::vec(col::kTextFaint), "%9.3f", it->time);
            ImGui::SameLine();
            ImGui::TextColored(col::vec(col::kAccent), "%-10s", it->source.c_str());
            ImGui::SameLine();
            const std::string text = it->data.is_null() ? it->message : it->message + " " + it->data.dump();
            ImGui::TextUnformatted(text.c_str());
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

  /// The Timing tab of Details (UI-SPEC 8.3, SPEC 17.3): how long each step takes, as `pipeline.timing` gives it, asked twice a second
  /// while the tab is open. The live path's parts add up to a frame set's time; the steps off it are listed apart.
  void draw_step_timing() {
    const double t = oi::now();
    if (t - step_timing_asked_ >= 0.5) {
      step_timing_asked_ = t;
      client_->run("pipeline.timing", oi::Json::object(), [this](const oi::Client::Reply& r) {
        if (r.ok) step_timing_ = r.result;
      });
    }
    const oi::Json& r = step_timing_;
    const std::uint64_t frames = r.is_object() ? r.value("frames", std::uint64_t{0}) : 0;
    if (frames == 0) {
      ui::caption("Nothing to show yet: the time each step takes appears here once tracking has processed some frames.");
      return;
    }
    const double period_ms = r.value("period_ms", 0.0);
    const oi::Json& live = r["live"];
    // A step's name as the Data pipeline shows it: its component's title, then its ID when that differs.
    std::map<std::string, std::string> component_of;
    for (const auto& st : steps_in_use()) component_of[st.id] = st.component;
    auto title = [&](const std::string& step) {
      const auto it = component_of.find(step);
      const std::string component = it == component_of.end() ? step : it->second;
      const oi::Json* e = catalog_entry(component);
      std::string name = e ? e->value("name", component) : component;
      if (step != component) name += " (" + step + ")";
      return name;
    };
    auto number = [](const oi::Json& j, const char* key) { return j.contains(key) && j[key].is_number() ? j[key].get<double>() : oi::kNaN; };
    auto shown = [](double v, const char* fmt, char* out, std::size_t n) {
      if (std::isnan(v)) {
        std::snprintf(out, n, "-");
      } else {
        std::snprintf(out, n, fmt, v);
      }
    };
    char buf[160];
    const double process = number(live, "process_ms");
    const double share = number(live, "share");
    std::snprintf(buf, sizeof buf, "A frame set takes %.3f ms: %.0f%% of the %.3f ms the cameras allow.", process, share * 100, period_ms);
    ImGui::PushStyleColor(ImGuiCol_Text, col::vec(share >= 1.0 ? col::kBad : col::kText));
    ImGui::TextUnformatted(buf);
    ImGui::PopStyleColor();
    if (ImGui::IsItemHovered()) {
      ui::tooltip("From the live thread picking up a frame set to its sample being ready: the parts below add up to it. Above 100%% the live path cannot keep up with the cameras and tracks only the newest frame sets.");
    }
    std::snprintf(buf, sizeof buf, "Mean over the last %.0f s (%llu frame sets).", r.value("span_s", 0.0), static_cast<unsigned long long>(frames));
    ui::caption("%s", buf);
    ImGui::Spacing();

    auto row = [&](const std::string& name, const char* where, const oi::Json& e, int indent, const std::string& tip) {
      ImGui::TableNextColumn();
      if (indent > 0) ImGui::Indent(14.0f * static_cast<float>(indent));
      ImGui::TextUnformatted(name.c_str());
      if (indent > 0) ImGui::Unindent(14.0f * static_cast<float>(indent));
      if (!tip.empty() && ImGui::IsItemHovered()) ui::tooltip("%s", tip.c_str());
      ImGui::TableNextColumn();
      ImGui::TextColored(col::vec(col::kTextDim), "%s", where);
      ImGui::PushFont(ui::fonts().mono);
      char ms[32], pct[32];
      shown(number(e, "mean_ms"), "%.3f", ms, sizeof ms);
      const double sh = number(e, "share");
      shown(std::isnan(sh) ? sh : sh * 100, "%.1f%%", pct, sizeof pct);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(ms);
      ImGui::TableNextColumn();
      ImGui::TextUnformatted(pct);
      ImGui::PopFont();
    };
    auto ran_tip = [&](const oi::Json& e, const std::string& what) {
      const double ran = number(e, "ran");
      std::string tip = what;
      if (!std::isnan(ran) && ran < 0.995) {
        std::snprintf(buf, sizeof buf, " It ran on %.0f%% of the frame sets (an eye not tracked, a sample the thread had no time for): its time is the mean when it ran, its share counts the others as 0.", ran * 100);
        tip += buf;
      }
      return tip;
    };
    auto header = [&](const char* first) {
      ImGui::TableSetupColumn(first, ImGuiTableColumnFlags_WidthStretch);
      ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, 56.0f);
      ImGui::TableSetupColumn("ms", ImGuiTableColumnFlags_WidthFixed, 74.0f);
      ImGui::TableSetupColumn("of a frame", ImGuiTableColumnFlags_WidthFixed, 74.0f);
      ImGui::TableHeadersRow();
    };

    ui::card_title("On the live path");
    if (ImGui::BeginTable("##live_timing", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
      header("Step");
      for (const auto& p : live["parts"]) {
        const std::string kind = p.value("kind", "");
        const std::string step = p.value("step", "");
        if (kind == "source") {
          row("The source's own outputs", "", p, 0, ran_tip(p, "What the source adds to each frame set before the steps run (a headset's head pose)."));
        } else if (kind == "frame_set") {
          row(title(step), "", p, 0, ran_tip(p, "A step on the whole frame set, before the eyes."));
        } else if (kind == "eyes") {
          row("The eyes", "", p, 0,
              ran_tip(p, "The left and right eye run at the same time, each on its own thread: the frame waits for the slower one, so this is the mean of the slower eye's steps, listed below for each eye."));
          for (const auto& e : live["eye_steps"]) {
            row(title(e.value("step", "")), e.value("eye", "").c_str(), e, 1, ran_tip(e, "One eye step on one eye."));
          }
        } else if (kind == "calibration") {
          row(title(step), "", p, 0, ran_tip(p, "A calibration's step on every frame: the gaze from its model."));
        } else {
          row("Everything else", "", p, 0,
              "The rest of what the live thread does for each frame set: waking the right eye's thread and waiting for it, locks, the views of a camera that sees both eyes. Not a step.");
        }
      }
      ImGui::EndTable();
    }
    const oi::Json& off = r["off_path"];
    bool any_off = false;
    for (const auto& e : off) any_off = any_off || std::isfinite(number(e, "mean_ms"));  // one that ran
    if (any_off) {
      ImGui::Spacing();
      ui::card_title("Off the live path");
      ui::caption("On threads of their own: they never delay a frame set, but a slow one misses samples (Frames lost, in Engine).");
      if (ImGui::BeginTable("##off_timing", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        header("Step");
        for (const auto& e : off) {
          if (!std::isfinite(number(e, "mean_ms"))) continue;  // never ran in the window
          const std::string kind = e.value("kind", "");
          const std::string step = e.value("step", "");
          const std::string where = e.value("eye", "");
          if (kind == "read_ahead") {
            row(title(step), where.c_str(), e, 0, ran_tip(e, "A step that reads ahead: it runs on the samples after the live path, each a lookahead late."));
          } else if (kind == "analysis") {
            row(title(step), "", e, 0, ran_tip(e, "An analysis step: it runs on each sample after the live path published it."));
          } else {
            row("A calibration's run", "", e, 0, "What a calibration's procedure does with each sample while it runs (steps, targets, collecting).");
          }
        }
        ImGui::EndTable();
      }
    }
    ImGui::Spacing();
    ImGui::PushTextWrapPos(0);
    ui::caption("Wall-clock time, from a step's start to its end, measured by the engine on every frame set: a step that waits for another thread or for the operating system counts the wait; the figure cannot tell working from waiting.");
    ImGui::PopTextWrapPos();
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

  // The app runs its own engine (ENGINE-SPEC 4): the tracker and its channels; none with --connect.
  std::unique_ptr<oi::Engine> engine_;
  // Only the simulated latency test still drives the tracker directly (left as it is for now): no
  // test when connected to another engine.
  oi::Tracker* tracker_ = nullptr;
  // What the interface talks to (ENGINE-SPEC 6): everything it shows and does goes through it.
  std::unique_ptr<oi::Client> client_;
  bool capabilities_read_ = false;  // engine.describe read: the engine was reached
  std::string pending_profile_;     // --profile, for a remote engine not reached yet
  std::thread latency_thread_;
  std::mutex latency_mutex_;
  std::atomic<bool> latency_running_{false};
  LatencyView latency_view_;
  double latency_display_hz_ = 144;
  double latency_added_ms_ = 0;
  oi::TrackerStats stats_;
  // The status bar's losses: the total last seen, and until when to show them as still rising.
  std::uint64_t lost_seen_ = 0;
  double lost_rising_until_ = 0;
  std::vector<CameraTexture> textures_;
  static constexpr std::size_t kTintsPerView = 4;  // the one adjusted and the pinned ones
  std::array<Texture, oi::kMaxViews * kTintsPerView> tints_;
  std::function<void()> control_pin_;  // drawn by a control right after its + (the Eyes view's pin)
  int tint_slot_ = 0;                              // which of a view's the preview being drawn uses
  oi::Smoothed tint_smoothed_;                // the image a tint reads, when its preview smooths it
  std::vector<Toast> toasts_;
  std::mutex toast_mutex_;
  std::string error_;
  std::mutex error_mutex_;
  std::thread worker_;
  std::atomic<bool> busy_{false};
  bool failed_run_handled_ = false;  // the failed run now in the error state has been said and stopped
  std::mutex busy_mutex_;
  std::string busy_text_;
  std::string last_source_;
  std::string last_playback_;  // what played in place of the cameras when last drawn
  std::int64_t resume_at_ = -1;  // reprocessing from the playback bar: where to pause when it's done
  // Reprocess, asked first (draw_reprocess_dialog).
  bool reprocess_ask_ = false;
  bool reprocess_dialog_open_ = false;
  bool reprocess_from_bar_ = false;
  oi::Json reprocess_params_ = oi::Json::object();
  std::string reprocess_what_, reprocess_folder_;
  std::vector<std::string> reprocess_models_;
  std::int64_t reprocess_at_ = -1;
  std::string last_recording_;
  bool was_recording_ = false;
  bool was_tracking_ = false;
  SourceKind source_choice_ = SourceKind::Any;
  std::vector<SourceEntry> camera_types_;  // from engine.describe: what a new profile can start from (id, title, summary)
  int new_profile_type_ = 0;               // New profile: the camera type chosen (an index of camera_types_)
  std::vector<SourceEntry> sources_;       // from engine.describe: every source, the core's and those of the plugins that are on
  View view_ = View::Eyes;
  float rig_yaw_ = 35.0f, rig_pitch_ = 20.0f;  // Settings, Rig: how the drawing is turned
  int rig_selected_ = -1;   // Settings, Rig: the camera whose view was clicked
  int rig_scroll_to_ = -1;  // its card, to scroll to
  bool rig_mode_custom_ = false;             // Rig, Cameras card: Custom was picked, so the frame size and rate are shown whatever the mode
  bool rig_real_previews_ = false;           // Rig view: under the drawing, the cameras' own images (true) or the renders of the rig (D585)
  std::vector<CameraTexture> rig_camera_textures_;  // those images
  float rig_zoom_ = 1.0f;
  double rig_target_[3] = {0, 0, 0};  // the world point at the middle of the drawing: what it turns about
  bool rig_target_set_ = false;
  std::mutex rig_preview_mutex_;
  std::map<int, RigPreview> rig_previews_;  // by camera
  std::atomic<bool> rig_preview_busy_{false};
  std::uint64_t rig_preview_asks_ = 0;  // guarded by rig_preview_mutex_
  std::thread rig_preview_thread_;
  // Settings, Eye model: the kind of eye drawn by the ray tracer, from the front, drawn again in the background when its numbers change.
  struct EyePortraitView {
    std::string wanted;   // the population it should show (as JSON text)
    std::string fetched;  // the one the image is of
    Texture texture;
    oi::GrayImage gray;
    bool fresh = false;   // gray changed: upload it
  };
  std::mutex eye_portrait_mutex_;
  EyePortraitView eye_portrait_;
  std::atomic<bool> eye_portrait_busy_{false};
  std::thread eye_portrait_thread_;
  int view_request_ = -1;
  int forced_view_ = -1;
  bool forced_applied_ = false;
  ShownPreview preview_;
  std::string forced_preview_;
  Drag drag_;
  float camera_region_h_ = 0;     // ... and the eye region's block of it
  float camera_controls_h_ = -1;  // Cameras view: the height a camera's controls took under its image, last frame
  int roi_step_ = 32;  // Cameras view: how far the ROI arrows move it, px
  bool show_details_ = false;
  bool select_timing_tab_ = false;  // --details: Details opens on its Timing tab
  oi::Json step_timing_;           // the Details window's Timing tab: pipeline.timing's last reply
  double step_timing_asked_ = -1e9;  // when it was asked, the engine's clock
  bool show_settings_ = false;
  bool show_about_ = false;
  std::shared_ptr<const oi::Json> components_described_;  // components.describe, as last read
  std::string plugins_on_;       // which plugins were on and loaded then
  oi::Json component_catalog_;      // its components: every one that's on
  oi::Json plugin_modules_;      // plugins.list: the plugins found, on or off
  char plugins_search_[128] = {};
  std::string profile_needing_;  // a profile chosen whose plugins are off: the question to turn them on
  bool ask_profile_needs_ = false;
  oi::Json pending_import_;      // a profile file read by Load…, waiting for the answer to a name already taken
  bool ask_import_clash_ = false, import_clash_ = false, import_clash_built_in_ = false;
  bool video_files_ = false;     // the engine can play video files (engine.describe)
  oi::Json component_kinds_;        // component_kinds()
  oi::Json output_definitions_;  // docs/outputs/**/*.json, compiled in
  std::string help_selected_;
  std::string help_output_;      // the output whose definition is shown
  bool help_scroll_top_ = false;  // a page was chosen: the right side starts at its top
  bool remember_profile_ = false;  // off in smoke and screenshot runs
  std::string remembered_profile_;
  std::string loading_profile_;     // being loaded in the background: the start screen marks it
  oi::Json profile_starts_;         // starts per profile (preferences), read once
  bool was_running_ = false;        // to count a start once
  bool open_profile_list_ = false;  // the start screen's All profiles, opened (smoke runs)
  bool open_play_popup_ = false;    // the start screen's Play, opened (smoke runs)
  bool open_main_menu_ = false;     // the ☰ menu, opened (smoke runs)
  bool open_new_profile_ = false;   // the start screen's New profile, opened (smoke runs)
  /// What the Play dialog says of the file chosen (playback.inspect), asked for in the background when the path stops changing.
  struct PlayThumb {
    std::vector<std::uint8_t> gray;
    int width = 0, height = 0;
    Texture texture;
  };
  struct PlayLook {
    std::string wanted;   // the request that should be shown, as text
    std::string fetched;  // the request `result` is the answer to
    double changed_at = 0;
    bool busy = false, fresh = false;
    oi::Json result;                 // the answer, its pixels moved to `thumbs`
    std::vector<PlayThumb> thumbs;   // a recording's: a frame per camera; videos: one per video
    std::vector<PlayThumb> stale;    // replaced by the thread that asks: their textures go on the main thread (OpenGL's)
    std::string error;
  };
  std::mutex play_look_mutex_;
  PlayLook play_look_;
  std::thread play_look_thread_;
  int settings_tab_request_ = -1;
  oi::Json calibration_check_;           // a file the steps in use can't use: calibration.check's answer
  bool open_calibration_steps_ = false;  // the dialog that says why opens next frame
  std::mutex devices_mutex_;
  std::string devices_source_;  // the source whose devices were looked for
  oi::Json devices_found_;      // its devices (source.devices); null until looked for
  std::atomic<bool> devices_listing_{false};
  std::thread devices_thread_;
  bool quit_dialog_ = false;     // open the "Save changes?" dialog next frame
  bool record_confirm_open_ = false;  // open "Record anyway?" next frame
  double disk_full_seen_ = 0;         // the last "recording stopped: disk full" event shown
  oi::Json record_confirm_;           // the disk check it shows
  bool quit_confirmed_ = false;  // the user chose to quit (saved or not)
  bool quit_built_in_ = false;   // the profile can't be saved over: save as a new one
  std::vector<std::string> quit_changes_;
  bool save_dialog_for_settings_ = false;  // the question asked as Settings closes, not on quitting
  bool settings_was_open_ = false;
  bool settings_close_confirmed_ = false;
  std::vector<std::string> settings_changes_at_open_;  // unsaved changes when Settings opened
  char profile_search_[128] = {};  // the profile list's search field
  oi::Json profile_read_;          // Settings · Profiles: the selected profile's content (profile.read) for its summary
  std::string profile_read_key_;
  double profile_read_at_ = 0;
  std::string profiles_selected_;  // Settings · Profiles: the one whose page is open (empty: the one in use)
  bool play_process_ = false;  // the main screen's files popup: Process (true) or Play
  int play_videos_ = 0;        // in it: 0 a recording, 1 videos
  std::string type_path_;    // a slider double-clicked: typed into on the next frame
  bool stepper_engaged_ = false;  // a − or + of the control being drawn is hovered or held
  std::string engaged_path_;  // the setting last hovered or in use in a row (a group's: the part), for previews
  std::set<ImGuiID> groups_drawn_;  // groups drawn this frame, by place (UI-SPEC 13.3)
  int groups_frame_ = -1;
  std::set<std::string> aim_custom_;  // each Angles group whose Aim is Custom by choice (or by typing the angles), though they match an eye
  std::map<std::string, int> range_last_;  // each range's handle last used: 0 the smallest, 1 the largest
  std::string nudge_path_;   // the slider the arrow keys move ("" for none)
  bool nudging_ = false;     // an arrow-key edit is in progress (logged as one)
  int nudge_frame_ = 0;      // the last frame the selected slider was drawn
  std::string selected_step_;  // Tracking: the box whose card shows at the side ("#add": the Add card)
  std::map<std::string, std::string> step_help_output_;  // per step: the output whose definition is open
  bool open_step_help_ = false;  // --step-help: "About this step" open at first
  bool target_window_ = true;  // smoke runs: off unless --target-window (it covers a screen)
  bool gaze_overlay_ = false;  // the gaze on the calibration screen, over everything (Calibrate)
  oi::Json gaze_points_ = oi::Json::array();  // the last calibration's frames, at each target (calibration.points)
  std::string gaze_points_time_;              // the result they're from
  bool counter_seconds_ = false;              // the playback bar's position as a time, not a frame
  // What the procedure running fits on, every frame since it started (calibration.signal), followed
  // as it comes (draw_raw_pupils); the last result's names beside gaze_points_.
  std::uint64_t signal_run_ = 0;
  std::vector<std::string> signal_names_;
  std::vector<double> signal_t_;              // the engine's clock
  std::vector<double> signal_xy_[2];          // signal_names_.size() * 2 numbers a frame, each eye
  double signal_asked_ = -1e9;                // when it last asked (ImGui's clock)
  std::vector<std::string> gaze_signal_names_;  // the last result's (calibration.points: signal_points)
  int signal_shown_ = 0;                      // which of the points is drawn (0: what it fits on)
  int target_shown_ = -1;     // the calibration target on screen, and since when
  double target_since_ = 0;  // a step card to scroll to (clicked in the diagram)
  int settings_last_tab_ = -1;
  float profile_right_w_ = 0;  // the settings column's width in a Profile view, dragged (0: the default)
  char details_name_[128] = "";           // Settings · Profile · Details: the name being typed, and the profile it is for
  std::string details_name_for_;
  char details_desc_[4096] = "";          // the description being typed, applied when the box is left
  bool details_desc_active_ = false;
  Tab profile_view_ = Tab::Processing;  // Settings · Profile: Data pipeline, Rig or Eye model
  EyePart eye_hot_ = EyePart::None, eye_hot_next_ = EyePart::None;  // Eye model: the part whose row is hovered, last frame's and this's
  std::string eye_edit_error_;  // Eye model: why the last edit was refused
  int eye_forced_part_ = -1;    // --eye-part: a part lit for a screenshot
  bool eye_scroll_ = false;     // --eye-scroll
  Tab profile_view_shown_ = Tab::Active;  // the one drawn last (Active: none yet)
  double identify_until_ = 0;            // Identify displays flashes the numbers until this time
  std::string camera_way_pending_;      // a camera calibration to open once tracking, started for it, has a frame
  bool show_latency_ = false;
  bool show_log_ = false;
  std::vector<std::string> log_lines_;  // this run's recent log lines (poll_log)
  double log_polled_ = -1e9;
  std::string log_newest_error_, log_seen_error_;  // the error badge: newest error line, and the one seen
  char log_filter_[128] = "";
  bool log_problems_only_ = false;
  std::size_t log_shown_count_ = 0;
  double trace_window_ = 5;
  // Paused (UI-SPEC 6.1, D592): the panels hold the window [end - span, end] of the set time, scrolled by dragging and zoomed by the wheel;
  // `origin` is the newest row's time when it was paused, the 0 of the axis. Resume drops all of it.
  bool monitor_paused_ = false;
  bool monitor_pause_requested_ = false;
  double monitor_scroll_back_ = 0, monitor_scroll_span_ = 0;  // --monitor-pause: applied when the pause starts
  bool monitor_pause_file_ = false;  // paused on a file (its own time) or on the live traces
  double monitor_origin_ = 0, monitor_view_end_ = 0, monitor_view_span_ = 5;
  float time_axis_h_ = 0;  // Monitor: the bottom panel's time axis, for every plot area the same height
  float eyes_img_h_ = 0;     // Eyes: the images' height of the last frame
  float eyes_chrome_h_ = 0;  // Eyes: the height of all that is under the images (their settings, the switch row), measured on the last frame, so the images take the rest
  std::map<std::string, std::pair<double, double>> last_view_;  // Monitor: each panel's y range last drawn
  // Videos in place of the cameras (SPEC 16.1): one path per camera of the profile's source.
  std::vector<std::array<char, 512>> video_paths_;
  std::vector<std::string> sample_videos_;  // the defaults for the first cameras, when found
  bool as_recorded_ = false;                // open a recording with its own steps and settings
  char recording_folder_[512] = {};
  char calibration_path_[1024] = {};
  Placing placing_;  // a procedure placed by hand: the frame held, and what's placed (PLUGINS-SPEC 8.8.1)
  Refining refining_;  // a procedure that refines as frames come: how it stands (PLUGINS-SPEC 8.8.4)
  MirroredModels mirrored_;  // the models in effect and the rig, for the eye mark
  std::map<int, oi::EyeModelOnImage> eyes_on_image_;  // by view: the eye mark's globe setup, kept
  std::map<int, oi::GlintPlacesOnImage> places_on_image_;  // by view: where the model puts the lights' glints (the lights overlay, the search radius's preview), kept
  FixationsUi fixations_;  // on a file's fixations: what was found, and the targets typed in (PLUGINS-SPEC 8.8.3)
  char session_[128] = {};
  char profile_name_[128] = "My profile";
  char settings_filter_[128] = {};
  char all_filter_[128] = {};  // the Settings view's search
  int add_kind_ = 1;           // the Add card's kind: 1 tracking, 2 calibration, 3 analysis, 4 sinks (the source is not added here)
  std::string add_open_;       // the component whose whole description is open in it
  char add_filter_[128] = {};  // its search
  bool all_changed_only_ = false;
  std::map<std::string, bool> drawer_open_;  // each tab's Advanced drawer (preferences' advanced_open), read once
  bool drawers_loaded_ = false;
  bool other_ways_open_ = false;  // Calibrate's bar: the procedures with no targets shown beside the arrow
  std::set<std::string> cal_notes_seen_;  // Calibrate's notes said this frame
  bool smoke_screenshot_drawers_ = false;  // --drawer: opened for a picture, not remembered
  bool debug_open_all_ = false;  // the Debug tab: every image open (screenshots)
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

// Usage: openiris2 [--smoke SECONDS] [--videos | --profile NAME] [--idle] [--view N] [--screenshot FILE.ppm]
//   --smoke       start tracking automatically, quit after SECONDS, print the status (for tests)
//   --videos      with --smoke: use the demo video (looping) instead of synthetic eyes
//   --profile     load this profile first
//   --idle        with --smoke: don't start tracking (to see Setup)
//   --view N      while tracking: 0 Eyes, 1 Cameras, 2 Monitor, 3 Calibrate, 4 Debug (in debug mode)
//   --debug-open  in Debug, every image open
//   --drawer      every tab's Advanced drawer open (not remembered), and Calibrate's Other ways
//   --eye-part N  with --settings 7 (Eye model): light part N of the drawing, as if its row were hovered (1 globe's radius, 2 cornea's center,
//                 3 cornea's radius, 4 iris, 5 pupil's offset, 6 pupil size, 7 kappa, 8 reach, 9-12 the lens, 13-16 the derived rows)
//   --eye-scroll  with --settings 7: the numbers scrolled to their end
//   --preview K   in Eyes, show a parameter's preview on the right eye: a setting's path, or a preview
//                 shorthand (threshold-below…) for the first subject setting that declares it
//   --advanced    open Settings at the Hardware tab
//   --profiles    open Settings at the Profile tab
//   --about       open About OpenIris 2 (the version and build)
//   --plugin-page P open Settings, Plugins at a page: a component ID, "plugin:varjo" ("plugin:core"), "kind:eye_stage"…, or "about"
//   --settings N  open Settings at tab N (0 Active profile, 1 the source in Data pipeline, 2 Data pipeline,
//                 3 Plugins, 4 and 5 System, 6 Rig, 7 Eye model, 8 Details, 9 Profiles)
//   --step ID     with --settings: select that box in the Data pipeline (a stage ID, or "#add", or
//                 "#add:<kind>": tracking, calibration, analysis, sink)
//   --step-help   with --step: open its "About this step"
//   --search T    with --settings: fill the search boxes (System, Tracking, Add)
//   --run C J     with --smoke: run command C with JSON parameters J, before starting
//   --then C J    with --smoke: the same, once tracking has started (a calibration procedure)
//   --set P=V     with --smoke: change a setting once started (V as JSON, else text)
//   --quit-dialog with --smoke: show the "Save changes?" dialog once started
//   --monitor-pause BACK SPAN with --smoke: the Monitor paused, scrolled back BACK s and zoomed to SPAN s (use with --view 2)
//   --profile-list with --smoke --idle: open the start screen's All profiles
//   --play-popup  with --smoke --idle: open the start screen's Play
//   --close-settings with --smoke --settings N --set …: close Settings after the changes
//   --play-path P with --play-popup: the recording folder (or, with --play-videos, the videos) the dialog starts with
//   --play-videos with --play-popup: open on "Videos, one per camera"
//   --main-menu   with --smoke: open the ☰ menu
//   --screenshot  with --smoke: save the last frame drawn
//   --frames DIR  with --smoke: save a picture of the window (frame_00000.ppm, …) into the existing folder DIR every
//                 1/N s of the clock, N from --frame-rate (12), not before S seconds after tracking started, S from --frames-from (0)
//   --cameras-grid N with --smoke: Settings, Rig's tool with the printed dot grid open, at step N
//                 (0 what's needed, 1 the views of the page)
//   --camera-return S with --smoke: Calibrate's Set up the cameras… with the dot grid's tool open, closed S seconds later
//   --cameras-iris popup|rig with --smoke: the quick calibration by the iris, over Calibrate or as Settings, Rig's tool
//   --connect A   control the engine at A (host:port, or host for port 9010) instead of running one
int main(int argc, char** argv) {
  oi::start_log(oi::default_log_folder(), "openiris2");  // logs/openiris2_<date>_<time>.jsonl
  oi::tell_user_on_crash();
  double smoke = 0;
  bool videos = false;
  bool stay_idle = false;
  std::string screenshot;
  std::string frames_dir;      // --frames DIR: with --smoke, a screenshot every 1/frames_rate s into DIR
  double frames_rate = 12;     // --frame-rate N
  double frames_from = 0;      // --frames-from SECONDS: not before this long after tracking started
  std::string profile;
  std::string connect;  // --connect HOST:PORT: an engine elsewhere
  int view = -1;
  std::string preview;
  bool advanced = false;
  bool profiles_window = false;
  int settings_tab = -1;
  std::string step;
  std::string search;
  std::vector<std::string> sets;  // --set PATH=VALUE
  std::vector<std::pair<std::string, std::string>> runs;  // --run COMMAND JSON
  std::vector<std::pair<std::string, std::string>> thens;  // --then COMMAND JSON
  bool quit_dialog = false;
  double monitor_back = -1, monitor_span = 0;  // --monitor-pause
  bool new_profile = false;  // --new-profile
  bool profile_list = false;
  bool play_popup = false;
  bool play_videos_first = false;
  std::vector<std::string> play_paths;
  bool close_settings = false;
  bool main_menu = false;
  bool reprocess_dialog = false;
  int cameras_grid = -1;  // smoke: the printed dot grid's step open
  double camera_return = -1;  // smoke: --camera-return
  std::string cameras_iris;  // smoke: "popup" or "rig"
  bool calibrate = false;  // smoke: run the gaze calibration once tracking
  bool target_window = false;
  bool gaze_overlay = false;
  bool drawer = false;  // --drawer
  int eye_part = -1;        // --eye-part
  bool eye_scroll = false;  // --eye-scroll
  bool debug_open = false;  // --debug-open
  bool step_help = false;  // --step-help
  std::string plugin_page;  // --plugin-page: a component ID, "plugin:<name>", "kind:<kind>" or "about"
  bool log_window = false;
  bool details_window = false;  // --details
  bool about_window = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--smoke" && i + 1 < argc) smoke = std::atof(argv[++i]);
    else if (a == "--videos") videos = true;
    else if (a == "--idle") stay_idle = true;
    else if (a == "--profile" && i + 1 < argc) profile = argv[++i];
    else if (a == "--connect" && i + 1 < argc) connect = argv[++i];
    else if (a == "--view" && i + 1 < argc) view = std::atoi(argv[++i]);
    else if (a == "--preview" && i + 1 < argc) preview = argv[++i];
    else if (a == "--advanced") advanced = true;
    else if (a == "--profiles") profiles_window = true;
    else if (a == "--settings" && i + 1 < argc) settings_tab = std::atoi(argv[++i]);
    else if (a == "--step" && i + 1 < argc) step = argv[++i];
    else if (a == "--search" && i + 1 < argc) search = argv[++i];
    else if (a == "--set" && i + 1 < argc) sets.push_back(argv[++i]);
    else if (a == "--run" && i + 2 < argc) {
      runs.emplace_back(argv[i + 1], argv[i + 2]);
      i += 2;
    } else if (a == "--then" && i + 2 < argc) {
      thens.emplace_back(argv[i + 1], argv[i + 2]);
      i += 2;
    }
    else if (a == "--quit-dialog") quit_dialog = true;
    else if (a == "--monitor-pause" && i + 2 < argc) {
      monitor_back = std::atof(argv[++i]);
      monitor_span = std::atof(argv[++i]);
    }
    else if (a == "--new-profile") new_profile = true;
    else if (a == "--profile-list") profile_list = true;
    else if (a == "--play-popup") play_popup = true;
    else if (a == "--play-path" && i + 1 < argc) play_paths.emplace_back(argv[++i]);
    else if (a == "--play-videos") play_videos_first = true;
    else if (a == "--close-settings") close_settings = true;
    else if (a == "--main-menu") main_menu = true;
    else if (a == "--reprocess-dialog") reprocess_dialog = true;
    else if (a == "--step-help") step_help = true;
    else if (a == "--plugin-page" && i + 1 < argc) plugin_page = argv[++i];
    else if (a == "--log-window") log_window = true;
    else if (a == "--details") details_window = true;
    else if (a == "--about") about_window = true;
    else if (a == "--calibrate") calibrate = true;
    else if (a == "--camera-return" && i + 1 < argc) camera_return = std::atof(argv[++i]);
    else if (a == "--cameras-iris" && i + 1 < argc) cameras_iris = argv[++i];
    else if (a == "--cameras-grid" && i + 1 < argc) cameras_grid = std::atoi(argv[++i]);
    else if (a == "--target-window") target_window = true;
    else if (a == "--gaze-overlay") gaze_overlay = true;
    else if (a == "--drawer") drawer = true;
    else if (a == "--eye-part" && i + 1 < argc) eye_part = std::atoi(argv[++i]);
    else if (a == "--eye-scroll") eye_scroll = true;
    else if (a == "--debug-open") debug_open = true;
    else if (a == "--screenshot" && i + 1 < argc) screenshot = argv[++i];
    else if (a == "--frames" && i + 1 < argc) frames_dir = argv[++i];
    else if (a == "--frame-rate" && i + 1 < argc) frames_rate = std::atof(argv[++i]);
    else if (a == "--frames-from" && i + 1 < argc) frames_from = std::atof(argv[++i]);
    else if (a == "--describe") {
      // The components as they declare themselves, and the modules found (PLUGINS-SPEC 11.3, 17):
      // `openiris2 --describe [component]` prints components.describe's JSON and quits, without a window.
      const std::string id = i + 1 < argc && argv[i + 1][0] != '-' ? argv[++i] : "";
      oi::load_plugins();
      const nlohmann::json out = {{"components", oi::describe_components(id)}, {"kinds", oi::component_kinds()},
                                  {"families", oi::describe_families()}, {"modules", oi::plugin_modules_json()}};
      std::printf("%s\n", out.dump(2).c_str());
      return 0;
    }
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
  // The title says which build is running (SPEC 5.1): "OpenIris 2 0.1.0+b427aaf".
  // A window on another computer's engine says where (UI-SPEC 3).
  const std::string title = "OpenIris 2  " + oi::build_id() + (connect.empty() ? std::string() : "  ·  remote: " + connect);
  if (smoke > 0) {
    // A smoke run (tests, screenshots) never takes the keyboard: keys typed in another app must not
    // reach it (R would start a recording).
    glfwWindowHint(GLFW_FOCUSED, GLFW_FALSE);
    glfwWindowHint(GLFW_FOCUS_ON_SHOW, GLFW_FALSE);
  }
  GLFWwindow* window = glfwCreateWindow(1440, 900, title.c_str(), nullptr, nullptr);
  if (!window) return 1;
  glfwSetWindowSizeLimits(window, 1000, 640, GLFW_DONT_CARE, GLFW_DONT_CARE);
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.IniFilename = nullptr;
  // Floating windows (Advanced settings, Profiles, Details, Tools) can be moved out of the main
  // window, onto another screen (UI-SPEC 9).
  io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;
  if (smoke > 0) io.ConfigFlags |= ImGuiConfigFlags_NoKeyboard;  // and ignores keys if it gets them anyway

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
  // Windows outside the main one (moved-out panels, the targets, the gaze overlay) get a
  // framebuffer that can be transparent: the gaze overlay asks not to be cleared by the renderer
  // (ImGuiViewportFlags_NoRendererClear) and is cleared to nothing here, so only its dots show.
  glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
  {
    ImGuiPlatformIO& pio = ImGui::GetPlatformIO();
    static void (*render_window)(ImGuiViewport*, void*) = pio.Renderer_RenderWindow;
    pio.Renderer_RenderWindow = [](ImGuiViewport* viewport, void* arg) {
      if (viewport->Flags & ImGuiViewportFlags_NoRendererClear) {
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
      }
      if (render_window) render_window(viewport, arg);
    };
  }

  int exit_code = 0;
  {
    App app(connect);
    g_app = &app;
    glfwSetDropCallback(window, glfw_drop);
    if (!profile.empty()) app.load_profile(profile);
    // The profile used last time; not in smoke runs, which mustn't change what the user sees.
    // The profile used last time: only for the app's own engine; one it connects to stays as it is.
    if (smoke <= 0 && profile.empty() && app.local()) app.restore_last_profile();
    if (!preview.empty()) app.force_preview(preview);
    if (drawer) app.show_drawers();
    if (eye_part >= 0) app.light_eye_part(eye_part);
    if (eye_scroll) app.scroll_eye_table();
    if (debug_open) app.open_debug_images();
    if (smoke > 0) app.target_window(target_window);
    if (gaze_overlay) app.gaze_overlay(true);
    if (advanced) app.show_advanced();
    if (profiles_window) app.show_profiles();
    if (settings_tab >= 0) app.show_settings(settings_tab);
    if (!step.empty()) app.select_step(step);
    if (step_help) app.open_step_help();
    if (!search.empty()) app.search_settings(search);
    if (!plugin_page.empty()) app.show_plugin_page(plugin_page);
    if (log_window) app.show_log();
    if (details_window) app.show_details_timing();
    if (about_window) app.show_about();
    const double t_start = oi::now();
    bool started = false;
    int frames_saved = 0;
    double frames_next = 0;
    double t_tracking = -1;  // when tracking was started (smoke runs), for --frames-from
    // One frame: the loop draws it, and so does the window system's own loop while a window is being
    // resized or moved (macOS, Windows): glfwPollEvents does not return during a drag, and without this
    // the last frame would only be stretched until the mouse is released.
    bool in_frame = false;
    auto draw_frame = [&] {
      if (in_frame) return;
      in_frame = true;
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    app.draw();
    if (app.quit_now()) glfwSetWindowShouldClose(window, 1);
    ImGui::Render();
    int w = 0;
    int h = 0;
    glfwGetFramebufferSize(window, &w, &h);
    glViewport(0, 0, w, h);
    const ImVec4 bg = col::vec(col::kBackground);
    glClearColor(bg.x, bg.y, bg.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
      GLFWwindow* main_context = glfwGetCurrentContext();
      ImGui::UpdatePlatformWindows();
      ImGui::RenderPlatformWindowsDefault();
      glfwMakeContextCurrent(main_context);
    }
    if (!screenshot.empty() && glfwWindowShouldClose(window)) save_screenshot(screenshot, w, h);
    // --frames: the app's own screens in motion, a picture every 1/frames_rate s of the clock (a movie
    // is made from them with ffmpeg; docs/manual/media has the recipe).
    if (smoke > 0 && !frames_dir.empty() && frames_rate > 0 && t_tracking >= 0 && oi::now() - t_tracking >= frames_from &&
        oi::now() >= frames_next) {
      char name[32];
      std::snprintf(name, sizeof name, "/frame_%05d.ppm", frames_saved++);
      save_screenshot(frames_dir + name, w, h);
      frames_next = std::max(frames_next + 1.0 / frames_rate, oi::now());
    }
    glfwSwapBuffers(window);
      in_frame = false;
    };
    static std::function<void()> s_draw;
    s_draw = draw_frame;
    glfwSetWindowRefreshCallback(window, [](GLFWwindow*) { s_draw(); });
    glfwSetFramebufferSizeCallback(window, [](GLFWwindow*, int, int) { s_draw(); });
    while (!glfwWindowShouldClose(window)) {
      if (smoke > 0) {
        const double t = oi::now() - t_start;
        if (!started && t > 0.3 && app.ready()) {
          started = true;
          if (videos) app.command("source.set", {{"type", "oi.cameras.samples"}});
          for (const auto& [name, params] : runs) {
            const oi::Json p = oi::Json::parse(params, nullptr, false);
            app.command(name, p.is_object() ? p : oi::Json::object());
          }
          if (!stay_idle) app.command("tracking.start");
          t_tracking = oi::now();
          for (const auto& [name, params] : thens) {
            const oi::Json p = oi::Json::parse(params, nullptr, false);
            app.command(name, p.is_object() ? p : oi::Json::object());
          }
          if (calibrate) app.start_grid();
          if (cameras_grid >= 0) app.open_cameras_grid(cameras_grid);
          if (camera_return >= 0) app.smoke_camera_return(camera_return);
          if (!cameras_iris.empty()) app.open_cameras_iris(cameras_iris == "popup");
          if (view >= 0) app.select_view(view);
          if (!step.empty()) app.select_step(step);  // again: a step of the profile the runs loaded
          for (const auto& kv : sets) {
            const auto eq = kv.find('=');
            if (eq == std::string::npos) continue;
            oi::Json value = oi::Json::parse(kv.substr(eq + 1), nullptr, false);
            if (value.is_discarded()) value = kv.substr(eq + 1);
            app.command("settings.set", {{"path", kv.substr(0, eq)}, {"value", value}});
          }
          if (quit_dialog) app.show_quit_dialog();
          if (monitor_back >= 0) app.pause_monitor(monitor_back, monitor_span);
          if (new_profile) app.show_new_profile();
          if (profile_list) app.show_profile_list();
          if (play_popup) app.show_play_popup(play_paths, play_videos_first);
          if (close_settings) app.close_settings();
          if (main_menu) app.show_main_menu();
          if (reprocess_dialog) app.show_reprocess_dialog();
          if (!app.last_error().empty()) {
            std::fprintf(stderr, "smoke: %s\n", app.last_error().c_str());
            exit_code = 1;
          }
        }
        if (t > smoke) glfwSetWindowShouldClose(window, 1);
      }
      glfwPollEvents();
      // Closing (the window's button, Cmd+Q): with unsaved changes, ask first.
      if (glfwWindowShouldClose(window) && smoke <= 0 && !app.may_quit()) glfwSetWindowShouldClose(window, 0);
      draw_frame();
      // At most 120 frames a second, and 30 while recording. Vsync paces the window where it works;
      // where it doesn't, the window would draw as fast as it can. And where the drawing is done
      // without a graphics card (a remote desktop draws in software), 60 frames a second take a
      // whole core: while recording, that core goes to the recording (two cameras at 500 Hz on an
      // 8-core Xeon: 1.3 cores drawing at 60, 0.4 at 30).
      {
        static auto next_frame = std::chrono::steady_clock::now();
        const auto now_t = std::chrono::steady_clock::now();
        const auto period = std::chrono::microseconds(app.recording() ? 33333 : 8333);
        next_frame = std::max(next_frame + period, now_t);
        if (next_frame > now_t) std::this_thread::sleep_until(next_frame);
      }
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
