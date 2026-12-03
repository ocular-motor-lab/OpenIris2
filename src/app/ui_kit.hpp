// The look of the OpenIris 2 user interface: colors, fonts, and a few widgets Dear ImGui doesn't
// have (buttons with drawn icons, status pills, cards). Everything here is about appearance; what
// the buttons do lives in main.cpp.
#pragma once

#include <imgui.h>

namespace ui {

// ---- Colors ----

namespace color {
inline constexpr ImU32 rgb(unsigned v, unsigned a = 255) {
  return IM_COL32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, a);
}
inline ImVec4 vec(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

// The OpenIris logo's colors (the PI, 2026-11-16: "brand it more like the open iris logo… use the
// green instead of the blue"): its warm black for the dark grays, its lime iris for the one
// interactive color, with dark text on it.
inline constexpr ImU32 kBackground = rgb(0x141413);  // behind everything
inline constexpr ImU32 kPanel = rgb(0x1A1A19);       // sidebars, bars
inline constexpr ImU32 kCard = rgb(0x222220);        // grouped content
inline constexpr ImU32 kField = rgb(0x2D2D2A);       // inputs, sliders
inline constexpr ImU32 kFieldHover = rgb(0x363633);
inline constexpr ImU32 kFieldActive = rgb(0x40403C);
inline constexpr ImU32 kBorder = rgb(0x30302D);
inline constexpr ImU32 kText = rgb(0xEDEDE8);
inline constexpr ImU32 kTextDim = rgb(0x9A9A92);
inline constexpr ImU32 kTextFaint = rgb(0x67675F);
inline constexpr ImU32 kAccent = rgb(0xD7DF23);  // the one interactive color: the logo's iris
inline constexpr ImU32 kAccentHover = rgb(0xE3EA5A);
inline constexpr ImU32 kAccentActive = rgb(0xBDC51B);
inline constexpr ImU32 kOnAccent = rgb(0x1C1C10);  // text on it
inline constexpr ImU32 kRecord = rgb(0xE5484D);
inline constexpr ImU32 kRecordHover = rgb(0xF0666A);
inline constexpr ImU32 kGood = rgb(0x30A46C);
inline constexpr ImU32 kWarn = rgb(0xF5A524);
inline constexpr ImU32 kBad = rgb(0xE5484D);
// Traces: left eye blue, right eye orange; y lighter than x.
inline constexpr ImU32 kLeft = rgb(0x4C8DFF);
inline constexpr ImU32 kLeftLight = rgb(0x9DC1FF);
inline constexpr ImU32 kRight = rgb(0xFF8A3D);
inline constexpr ImU32 kRightLight = rgb(0xFFC496);
// Both eyes together (PLUGINS-SPEC 20: their mean, or a webcam network's one gaze), white.
inline constexpr ImU32 kBoth = rgb(0xF2F2F2);
// A panel's other lines (the head's angles, an output's numbers), in turn: none an eye's color.
inline constexpr ImU32 kLines[] = {rgb(0x2DD4BF), rgb(0xF472B6), rgb(0xA78BFA)};  // teal, pink, violet
// The rig's lights (the cameras are kGood, the green).
inline constexpr ImU32 kLight = rgb(0xFFD43B);
// Calibration's steps and procedures in the Data pipeline (UI-SPEC 4).
inline constexpr ImU32 kCalibration = rgb(0xA78BFA);  // violet: the accent is the logo's lime
// Models in the Data pipeline (the PI, 2026-11-19: "a slightly different color"): their ports,
// names and lines, a gray leaning to calibration's violet.
inline constexpr ImU32 kModel = rgb(0xB3A8D9);
/// A color with another alpha.
inline constexpr ImU32 alpha(ImU32 c, unsigned a) { return (c & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT); }
}  // namespace color

// ---- Fonts ----

struct Fonts {
  ImFont* body = nullptr;   // labels, controls
  ImFont* small = nullptr;  // captions, status bar
  ImFont* title = nullptr;  // section and app titles
  ImFont* large = nullptr;  // big numbers, empty states
  ImFont* mono = nullptr;   // numbers in tables, the event log
};
Fonts& fonts();

/// Loads the embedded fonts. `raster` renders glyphs at a higher resolution for Retina screens
/// (framebuffer pixels per window point); `scale` enlarges everything on high-DPI Windows/Linux.
void load_fonts(float raster, float scale);
/// Colors, rounding and spacing for Dear ImGui and ImPlot.
void apply_theme(float scale);

// ---- Widgets ----

enum class Icon { None, Play, Pause, Stop, Record, StepBack, StepForward, Folder, Eye, Up, Down, Left, Right, Close, Plus, Reset, Menu, Lock, Panel };
enum class Tone { Primary, Danger, Neutral, Ghost };

/// A button with a drawn icon and an optional label. `height` 0: the normal control height.
bool icon_button(const char* id, Icon icon, const char* label, Tone tone, bool enabled = true, float height = 0,
                 float min_width = 0);
/// The OpenIris logo (docs/images/logo.svg in the OpenIris repository): the eye, its lime iris and
/// pupil, and the red tracking cross, centered at `center`, `size` wide.
void draw_logo(ImDrawList* dl, ImVec2 center, float size);
/// Draws an icon centered at `center`, `size` wide.
void draw_icon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 col);

/// A rounded label with a colored dot: the state of the tracker, a status flag.
void pill(const char* text, ImU32 dot, bool pulse = false);
/// The same pill as a button that stops what it names: a stop square in place of the dot while `stoppable`. Returns true when
/// clicked (never while it isn't stoppable or `enabled`). Draw a tooltip after it as for any item.
bool state_pill(const char* id, const char* text, ImU32 dot, bool stoppable, bool enabled);
/// A small colored dot followed by text, on the current line.
void dot_text(ImU32 dot, const char* fmt, ...) IM_FMTARGS(2);
/// Caption text: small and dim.
void caption(const char* fmt, ...) IM_FMTARGS(1);
/// Starts a card (a rounded panel); end it with end_card(). Height 0 fits the content.
/// `accent` (0: none) makes the card a darker gray and draws a subdued bar of it down the card's left edge, to tell kinds of cards apart (the Rig's
/// cameras from its lights).
void begin_card(const char* id, float height = 0, ImU32 accent = 0);
void end_card();
/// Title text inside a card.
void card_title(const char* text);
/// A header for a group within a list ("Built in", "Can be added"): flush left, small capitals
/// in full-strength text, with a rule across the rest of the row and space above (UI-SPEC 9).
/// `first`: no space above (the first group).
void group_header(const char* text, bool first = false);
/// A padlock at the end of a row, the size of a control: what can't change now, and why when
/// hovered (`why`).
void lock_mark(const char* why);
/// A hover tooltip that wraps nicely.
void tooltip(const char* fmt, ...) IM_FMTARGS(1);
/// A selectable row with a title and a description, for choosing among options.
bool option_row(const char* id, const char* title, const char* description, bool selected, bool enabled = true);
/// An on/off switch (a pill with a knob), as tall as a line of text. Returns true when clicked: the
/// caller turns it.
bool toggle(const char* id, bool on, bool enabled = true);
/// A small "reset" button (a circular arrow) at the end of a row, `spacing` after the last item;
/// when `show` is false it only keeps the space, so controls stay aligned. Returns true when clicked.
bool reset_button(const char* id, bool show, const char* help, float spacing = 4.0f);
/// The spacing that puts reset_button() at the right end of a row ending at `right` (screen x).
float reset_spacing(float right);
/// The width reset_button() takes, including its gap.
float reset_button_width();
/// A slider with two handles, for a range (UI-SPEC 13.3): `lo` and `hi` between `min` and `max`,
/// with `text` written across it, as wide as the next item width. A press takes the nearer handle;
/// `*last` is the handle last used (0 the smallest, 1 the largest), drawn bold. The handles never
/// cross. Returns true when a value changed.
bool range_slider(const char* id, double* lo, double* hi, double min, double max, const char* text, int* last);
/// A row of joined buttons, one selected (tabs, views). Returns true when the choice changed.
bool segmented(const char* id, const char* const* labels, int count, int* current, float height = 0);
/// A row of joined buttons for clockwise turns, `degrees` (0, 90, 180, 270), each an up arrow turned by it and its degrees, one
/// selected: where the top of something ends up. Returns true when the choice changed.
bool turns(const char* id, const int* degrees, int count, int* current, float height = 0);
/// The same choice as a drop-down of `width`: the arrow turned by the chosen degrees, and the list of them. Returns true when the choice changed.
bool turns_combo(const char* id, const int* degrees, int count, int* current, float width);
/// A spinning arc: something is starting or loading.
void spinner(ImDrawList* dl, ImVec2 center, float radius, ImU32 col);
/// Pulse 0..1 for blinking indicators.
float pulse();

}  // namespace ui
