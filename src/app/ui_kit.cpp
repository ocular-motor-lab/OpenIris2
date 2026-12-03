#include "ui_kit.hpp"

#include <algorithm>
#include <cctype>
#include <string>

#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <functional>

#include <implot.h>

#include "openiris/measures.hpp"

#include "cousine_regular.h"
#include "roboto_medium.h"

namespace ui {

Fonts& fonts() {
  static Fonts f;
  return f;
}

void load_fonts(float raster, float scale) {
  ImGuiIO& io = ImGui::GetIO();
  io.Fonts->Clear();
  // Latin, Greek (λ σ θ), punctuation such as … – ·, arrows, and math (− √ ≈ ≤). A character the
  // font lacks shows as "?": Roboto has no arrows, so labels say "Left arrow", not ←.
  static const ImWchar ranges[] = {0x0020, 0x00FF, 0x0370, 0x03FF, 0x2000, 0x206F, 0x2190, 0x21FF, 0x2200, 0x22FF, 0};
  auto add = [&](const unsigned char* data, unsigned size, float px) {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;  // the data is static
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = false;
    return io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), static_cast<int>(size), px * raster * scale,
                                          &cfg, ranges);
  };
  Fonts& f = fonts();
  f.body = add(roboto_medium_ttf, roboto_medium_ttf_size, 15.0f);
  f.small = add(roboto_medium_ttf, roboto_medium_ttf_size, 13.0f);
  f.title = add(roboto_medium_ttf, roboto_medium_ttf_size, 18.0f);
  f.large = add(roboto_medium_ttf, roboto_medium_ttf_size, 24.0f);
  f.mono = add(cousine_regular_ttf, cousine_regular_ttf_size, 13.5f);
  io.FontDefault = f.body;
  io.FontGlobalScale = 1.0f / raster;
}

void apply_theme(float scale) {
  using namespace color;
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  s.WindowPadding = ImVec2(14, 12);
  s.FramePadding = ImVec2(10, 6);
  s.CellPadding = ImVec2(8, 5);
  s.ItemSpacing = ImVec2(10, 8);
  s.ItemInnerSpacing = ImVec2(8, 6);
  s.IndentSpacing = 16;
  s.ScrollbarSize = 10;
  s.GrabMinSize = 12;
  s.WindowBorderSize = 0;
  s.ChildBorderSize = 0;
  s.PopupBorderSize = 1;
  s.FrameBorderSize = 0;
  s.TabBorderSize = 0;
  s.WindowRounding = 10;
  s.ChildRounding = 10;
  s.FrameRounding = 6;
  s.PopupRounding = 8;
  s.ScrollbarRounding = 8;
  s.GrabRounding = 6;
  s.TabRounding = 6;
  s.SeparatorTextBorderSize = 1;
  s.WindowTitleAlign = ImVec2(0.0f, 0.5f);
  s.SelectableTextAlign = ImVec2(0.0f, 0.5f);

  ImVec4* c = s.Colors;
  c[ImGuiCol_Text] = vec(kText);
  c[ImGuiCol_TextDisabled] = vec(kTextFaint);
  c[ImGuiCol_WindowBg] = vec(kPanel);
  c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_PopupBg] = vec(kCard);
  c[ImGuiCol_Border] = vec(kBorder);
  c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_FrameBg] = vec(kField);
  c[ImGuiCol_FrameBgHovered] = vec(kFieldHover);
  c[ImGuiCol_FrameBgActive] = vec(kFieldActive);
  c[ImGuiCol_TitleBg] = vec(kPanel);
  c[ImGuiCol_TitleBgActive] = vec(kCard);
  c[ImGuiCol_TitleBgCollapsed] = vec(kPanel);
  c[ImGuiCol_MenuBarBg] = vec(kPanel);
  c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ScrollbarGrab] = vec(kField);
  c[ImGuiCol_ScrollbarGrabHovered] = vec(kFieldHover);
  c[ImGuiCol_ScrollbarGrabActive] = vec(kFieldActive);
  c[ImGuiCol_CheckMark] = vec(kAccent);
  c[ImGuiCol_SliderGrab] = vec(kAccent);
  c[ImGuiCol_SliderGrabActive] = vec(kAccentHover);
  c[ImGuiCol_Button] = vec(kField);
  c[ImGuiCol_ButtonHovered] = vec(kFieldHover);
  c[ImGuiCol_ButtonActive] = vec(kFieldActive);
  c[ImGuiCol_Header] = vec(alpha(kAccent, 40));
  c[ImGuiCol_HeaderHovered] = vec(alpha(kAccent, 26));
  c[ImGuiCol_HeaderActive] = vec(alpha(kAccent, 60));
  c[ImGuiCol_Separator] = vec(kBorder);
  c[ImGuiCol_SeparatorHovered] = vec(kAccent);
  c[ImGuiCol_SeparatorActive] = vec(kAccent);
  c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_ResizeGripHovered] = vec(kAccent);
  c[ImGuiCol_ResizeGripActive] = vec(kAccent);
  c[ImGuiCol_Tab] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TabHovered] = vec(kFieldHover);
  c[ImGuiCol_TabSelected] = vec(kField);
  c[ImGuiCol_TabSelectedOverline] = vec(kAccent);
  c[ImGuiCol_TabDimmed] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TabDimmedSelected] = vec(kField);
  c[ImGuiCol_TableHeaderBg] = vec(kCard);
  c[ImGuiCol_TableBorderStrong] = vec(kBorder);
  c[ImGuiCol_TableBorderLight] = vec(kBorder);
  c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
  c[ImGuiCol_TableRowBgAlt] = ImVec4(1, 1, 1, 0.02f);
  c[ImGuiCol_TextSelectedBg] = vec(alpha(kAccent, 80));
  c[ImGuiCol_NavHighlight] = vec(kAccent);
  c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.5f);
  s.ScaleAllSizes(scale);

  ImPlotStyle& p = ImPlot::GetStyle();
  p.LineWeight = 1.6f;
  p.PlotPadding = ImVec2(8, 8);
  p.LabelPadding = ImVec2(6, 4);
  p.LegendPadding = ImVec2(8, 4);
  p.LegendInnerPadding = ImVec2(6, 3);
  p.LegendSpacing = ImVec2(10, 0);
  p.PlotBorderSize = 0;
  p.MinorAlpha = 0.5f;
  ImVec4* pc = p.Colors;
  pc[ImPlotCol_FrameBg] = ImVec4(0, 0, 0, 0);
  pc[ImPlotCol_PlotBg] = vec(kCard);
  pc[ImPlotCol_PlotBorder] = ImVec4(0, 0, 0, 0);
  pc[ImPlotCol_LegendBg] = vec(rgb(0x1F232A, 220));
  pc[ImPlotCol_LegendBorder] = ImVec4(0, 0, 0, 0);
  pc[ImPlotCol_LegendText] = vec(kTextDim);
  pc[ImPlotCol_TitleText] = vec(kText);
  pc[ImPlotCol_InlayText] = vec(kTextDim);
  pc[ImPlotCol_AxisText] = vec(kTextDim);
  pc[ImPlotCol_AxisGrid] = vec(rgb(0xFFFFFF, 14));
  pc[ImPlotCol_AxisTick] = vec(rgb(0xFFFFFF, 30));
  pc[ImPlotCol_Selection] = vec(kAccent);
  pc[ImPlotCol_Crosshairs] = vec(kTextDim);
}

float reset_button_width() { return ImGui::GetFrameHeight() + 4.0f; }

float reset_spacing(float right) { return std::max(4.0f, right - ImGui::GetFrameHeight() - ImGui::GetItemRectMax().x); }

bool reset_button(const char* id, bool show, const char* help, float spacing) {
  ImGui::SameLine(0, spacing);
  const float s = ImGui::GetFrameHeight();
  if (!show) {
    ImGui::Dummy(ImVec2(s, s));
    return false;
  }
  const bool pressed = icon_button(id, Icon::Reset, nullptr, Tone::Ghost, true, s);
  if (ImGui::IsItemHovered()) tooltip("%s", help);
  return pressed;
}

void lock_mark(const char* why) {
  const float s = ImGui::GetFrameHeight();
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImGui::Dummy(ImVec2(s, s));
  draw_icon(ImGui::GetWindowDrawList(), Icon::Lock, ImVec2(a.x + s * 0.5f, a.y + s * 0.5f), s * 0.55f, color::kTextDim);
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) tooltip("%s", why);
}

bool range_slider(const char* id, double* lo, double* hi, double min, double max, const char* text, int* last) {
  using namespace color;
  const ImGuiStyle& style = ImGui::GetStyle();
  const float w = ImGui::CalcItemWidth();
  const float h = ImGui::GetFrameHeight();
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(id, ImVec2(w, h));
  const bool hovered = ImGui::IsItemHovered();
  const bool active = ImGui::IsItemActive();
  const float grab = style.GrabMinSize;
  const float pad = 2.0f;
  const float usable = std::max(1.0f, w - 2 * pad - grab);
  const double span = max > min ? max - min : 1.0;
  auto x_of = [&](double v) { return a.x + pad + grab * 0.5f + static_cast<float>((v - min) / span) * usable; };
  const float mx = ImGui::GetIO().MousePos.x;
  if (ImGui::IsItemActivated()) {
    // The nearer handle; on a tie, the one the mouse is past.
    const float dl = std::fabs(mx - x_of(*lo));
    const float dh = std::fabs(mx - x_of(*hi));
    *last = dl < dh ? 0 : dh < dl ? 1 : (mx > x_of(*hi) ? 1 : 0);
  }
  bool changed = false;
  if (active) {
    double v = min + static_cast<double>((mx - a.x - pad - grab * 0.5f) / usable) * span;
    v = std::clamp(v, min, max);
    if (*last == 0) {
      v = std::min(v, *hi);
      changed = v != *lo;
      *lo = v;
    } else {
      v = std::max(v, *lo);
      changed = v != *hi;
      *hi = v;
    }
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, ImVec2(a.x + w, a.y + h), active ? kFieldActive : hovered ? kFieldHover : kField, style.FrameRounding);
  // The range between the handles, then the handles: the one last used bold.
  const float xl = x_of(*lo), xh = x_of(*hi);
  dl->AddRectFilled(ImVec2(xl, a.y + pad + 2), ImVec2(xh, a.y + h - pad - 2), alpha(kAccent, 60), style.GrabRounding);
  for (int k = 0; k < 2; ++k) {
    const float x = k == 0 ? xl : xh;
    const bool bold = *last == k;
    dl->AddRectFilled(ImVec2(x - grab * 0.5f, a.y + pad), ImVec2(x + grab * 0.5f, a.y + h - pad),
                      bold ? (active ? kAccentActive : kAccent) : alpha(kAccent, 140), style.GrabRounding);
  }
  const ImVec2 ts = ImGui::CalcTextSize(text);
  dl->AddText(ImVec2(a.x + (w - ts.x) * 0.5f, a.y + (h - ts.y) * 0.5f), kText, text);
  return changed;
}

bool segmented(const char* id, const char* const* labels, int count, int* current, float height) {
  using namespace color;
  if (height <= 0) height = ImGui::GetFrameHeight();
  const float pad = 16.0f;
  float total = 0;
  for (int i = 0; i < count; ++i) total += ImGui::CalcTextSize(labels[i]).x + 2 * pad;
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float rounding = ImGui::GetStyle().FrameRounding;
  dl->AddRectFilled(a, ImVec2(a.x + total + 4, a.y + height), kField, rounding);
  bool changed = false;
  float x = a.x + 2;
  ImGui::PushID(id);
  for (int i = 0; i < count; ++i) {
    const ImVec2 ts = ImGui::CalcTextSize(labels[i]);
    const float w = ts.x + 2 * pad;
    ImGui::SetCursorScreenPos(ImVec2(x, a.y));
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##seg", ImVec2(w, height))) {
      if (*current != i) changed = true;
      *current = i;
    }
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopID();
    const bool selected = *current == i;
    if (selected) {
      dl->AddRectFilled(ImVec2(x, a.y + 2), ImVec2(x + w, a.y + height - 2), kAccent, rounding - 1);
    } else if (hovered) {
      dl->AddRectFilled(ImVec2(x, a.y + 2), ImVec2(x + w, a.y + height - 2), kFieldHover, rounding - 1);
    }
    dl->AddText(ImVec2(x + pad, a.y + (height - ts.y) * 0.5f), selected ? kOnAccent : kTextDim, labels[i]);
    x += w;
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(a);
  ImGui::Dummy(ImVec2(total + 4, height));
  return changed;
}

/// An up arrow turned clockwise by `degrees`, centered on `c`: its tail, its tip and the two corners of its head.
static void draw_turned_arrow(ImDrawList* dl, ImVec2 c, float arrow, int degrees, ImU32 ink) {
  const float th = static_cast<float>(degrees) * 3.14159265f / 180.0f;
  const ImVec2 d(std::sin(th), -std::cos(th)), n(std::cos(th), std::sin(th));
  const float len = arrow * 0.36f, head = arrow * 0.26f;
  const ImVec2 tail(c.x - d.x * len, c.y - d.y * len), tip(c.x + d.x * len, c.y + d.y * len);
  const ImVec2 base(tip.x - d.x * head, tip.y - d.y * head);
  dl->AddLine(tail, base, ink, 2.0f);
  dl->AddTriangleFilled(tip, ImVec2(base.x + n.x * head * 0.75f, base.y + n.y * head * 0.75f),
                        ImVec2(base.x - n.x * head * 0.75f, base.y - n.y * head * 0.75f), ink);
}

bool turns_combo(const char* id, const int* degrees, int count, int* current, float width) {
  const float h = ImGui::GetFrameHeight();
  const float arrow = h * 0.85f;
  ImGui::PushID(id);
  ImGui::SetNextItemWidth(width);
  char preview[8];
  std::snprintf(preview, sizeof preview, "%d°", degrees[*current]);
  bool changed = false;
  ImDrawList* parent = ImGui::GetWindowDrawList();  // before BeginCombo: once it is open, the window's list is the popup's
  const bool open = ImGui::BeginCombo("##turns", "", ImGuiComboFlags_None);
  // The closed box: the arrow and its degrees, drawn over the empty preview.
  {
    const ImVec2 a = ImGui::GetItemRectMin();
    ImDrawList* dl = parent;
    draw_turned_arrow(dl, ImVec2(a.x + 8 + arrow * 0.5f, a.y + h * 0.5f), arrow, degrees[*current], color::kText);
    dl->AddText(ImVec2(a.x + 12 + arrow, a.y + (h - ImGui::GetTextLineHeight()) * 0.5f), color::kText, preview);
  }
  if (ImGui::IsItemHovered()) ui::tooltip("How the camera is mounted: the arrow is where the top of its sensor ends up (clockwise degrees).");
  if (open) {
    for (int i = 0; i < count; ++i) {
      ImGui::PushID(i);
      const ImVec2 a = ImGui::GetCursorScreenPos();
      if (ImGui::Selectable("##t", i == *current, 0, ImVec2(0, h))) {
        if (*current != i) changed = true;
        *current = i;
      }
      char text[8];
      std::snprintf(text, sizeof text, "%d°", degrees[i]);
      ImDrawList* dl = ImGui::GetWindowDrawList();
      draw_turned_arrow(dl, ImVec2(a.x + 4 + arrow * 0.5f, a.y + h * 0.5f), arrow, degrees[i], color::kText);
      dl->AddText(ImVec2(a.x + 8 + arrow, a.y + (h - ImGui::GetTextLineHeight()) * 0.5f), color::kText, text);
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::PopID();
  return changed;
}

bool turns(const char* id, const int* degrees, int count, int* current, float height) {
  using namespace color;
  if (height <= 0) height = ImGui::GetFrameHeight();
  const float arrow = height * 0.85f;
  char text[8][16];
  count = std::min(count, 8);
  float full = 0;
  for (int i = 0; i < count; ++i) {
    std::snprintf(text[i], sizeof text[i], "%d°", degrees[i]);
    full += 10.0f + arrow + 4.0f + ImGui::CalcTextSize(text[i]).x + 10.0f;
  }
  // In a narrow column the degrees are left out (the arrows say it; the tooltip has them): never wider than the room.
  const bool compact = full + 4 > ImGui::GetContentRegionAvail().x;
  const float pad = compact ? 6.0f : 10.0f;
  float total = 0;
  for (int i = 0; i < count; ++i) total += pad + arrow + (compact ? 0.0f : 4.0f + ImGui::CalcTextSize(text[i]).x) + pad;
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float rounding = ImGui::GetStyle().FrameRounding;
  dl->AddRectFilled(a, ImVec2(a.x + total + 4, a.y + height), kField, rounding);
  bool changed = false;
  float x = a.x + 2;
  ImGui::PushID(id);
  for (int i = 0; i < count; ++i) {
    const ImVec2 ts = ImGui::CalcTextSize(text[i]);
    const float w = pad + arrow + (compact ? 0.0f : 4.0f + ts.x) + pad;
    ImGui::SetCursorScreenPos(ImVec2(x, a.y));
    ImGui::PushID(i);
    if (ImGui::InvisibleButton("##turn", ImVec2(w, height))) {
      if (*current != i) changed = true;
      *current = i;
    }
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) {
      if (degrees[i] == 0) ui::tooltip("0°: not turned.");
      else ui::tooltip("%d° clockwise: the arrow is where the top of the camera's sensor ends up.", degrees[i]);
    }
    ImGui::PopID();
    const bool selected = *current == i;
    if (selected) {
      dl->AddRectFilled(ImVec2(x, a.y + 2), ImVec2(x + w, a.y + height - 2), kAccent, rounding - 1);
    } else if (hovered) {
      dl->AddRectFilled(ImVec2(x, a.y + 2), ImVec2(x + w, a.y + height - 2), kFieldHover, rounding - 1);
    }
    const ImU32 ink = selected ? kOnAccent : kTextDim;
    // An up arrow turned clockwise by the angle: its tail, its tip and the two corners of its head.
    const float th = static_cast<float>(degrees[i]) * 3.14159265f / 180.0f;
    const ImVec2 d(std::sin(th), -std::cos(th)), n(std::cos(th), std::sin(th));
    const ImVec2 c(x + pad + arrow * 0.5f, a.y + height * 0.5f);
    const float len = arrow * 0.36f, head = arrow * 0.26f;
    const ImVec2 tail(c.x - d.x * len, c.y - d.y * len), tip(c.x + d.x * len, c.y + d.y * len);
    const ImVec2 base(tip.x - d.x * head, tip.y - d.y * head);
    dl->AddLine(tail, base, ink, 2.0f);
    dl->AddTriangleFilled(tip, ImVec2(base.x + n.x * head * 0.75f, base.y + n.y * head * 0.75f),
                          ImVec2(base.x - n.x * head * 0.75f, base.y - n.y * head * 0.75f), ink);
    if (!compact) dl->AddText(ImVec2(x + pad + arrow + 4.0f, a.y + (height - ts.y) * 0.5f), ink, text[i]);
    x += w;
  }
  ImGui::PopID();
  ImGui::SetCursorScreenPos(a);
  ImGui::Dummy(ImVec2(total + 4, height));
  return changed;
}

void spinner(ImDrawList* dl, ImVec2 center, float radius, ImU32 col) {
  const float t = static_cast<float>(ImGui::GetTime()) * 5.0f;
  dl->PathArcTo(center, radius, t, t + 4.4f, 32);
  dl->PathStroke(col, 0, radius * 0.18f);
}

float pulse() { return 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 5.0f); }

void draw_logo(ImDrawList* dl, ImVec2 c, float size) {
  // In the SVG's units: a 79-unit square around the eye's center (115.06, 105.87).
  const float k = size / 79.0f;
  auto at = [&](float x, float y) { return ImVec2(c.x + (x - 115.06f) * k, c.y + (y - 105.87f) * k); };
  using color::rgb;
  const ImU32 black = rgb(0x231F20), white = rgb(0xFFFFFF), lime = rgb(0xD7DF23), red = rgb(0xE53935);
  // The eye: white, in a dark ring 5 units wide around radius 36.3.
  dl->AddCircleFilled(c, 38.8f * k, black, 64);
  dl->AddCircleFilled(c, 33.8f * k, white, 64);
  // The iris, the pupil and the reflection: each path is four quarter arcs, an ellipse whose
  // conjugate half-diameters u and v are the first two ends' offsets from its center.
  auto ellipse = [&](float ox, float oy, float ux, float uy, float vx, float vy, ImU32 col) {
    constexpr int n = 40;
    ImVec2 pts[n];
    for (int i = 0; i < n; ++i) {
      const float t = 6.2831853f * static_cast<float>(i) / n;
      pts[i] = at(ox + ux * std::cos(t) + vx * std::sin(t), oy + uy * std::cos(t) + vy * std::sin(t));
    }
    dl->AddConvexPolyFilled(pts, n, col);
  };
  ellipse(101.96f, 96.92f, 9.97f, 6.55f, -10.63f, 16.18f, lime);
  ellipse(100.62f, 96.04f, 3.99f, 2.62f, -4.25f, 6.47f, black);
  ellipse(101.78f, 108.77f, -4.66f, -3.06f, 3.23f, -4.91f, white);
  // The tracking cross, thicker when small (as the small icons have it), at least a pixel and a half.
  const float w = std::max(1.5f, (size < 40 ? 4.8f : 2.4f) * k);
  dl->AddLine(at(105.91f, 69.51f), at(95.33f, 122.57f), red, w);
  dl->AddLine(at(78.67f, 101.33f), at(122.57f, 90.75f), red, w);
}

void draw_icon(ImDrawList* dl, Icon icon, ImVec2 c, float s, ImU32 col) {
  const float h = s * 0.5f;
  switch (icon) {
    case Icon::None:
      break;
    case Icon::Play:
      dl->AddTriangleFilled(ImVec2(c.x - h * 0.75f, c.y - h), ImVec2(c.x - h * 0.75f, c.y + h), ImVec2(c.x + h, c.y), col);
      break;
    case Icon::Pause: {
      const float w = s * 0.3f;
      dl->AddRectFilled(ImVec2(c.x - h * 0.85f, c.y - h), ImVec2(c.x - h * 0.85f + w, c.y + h), col, 1.5f);
      dl->AddRectFilled(ImVec2(c.x + h * 0.85f - w, c.y - h), ImVec2(c.x + h * 0.85f, c.y + h), col, 1.5f);
      break;
    }
    case Icon::Stop:
      dl->AddRectFilled(ImVec2(c.x - h * 0.85f, c.y - h * 0.85f), ImVec2(c.x + h * 0.85f, c.y + h * 0.85f), col, 2.5f);
      break;
    case Icon::Record:
      dl->AddCircleFilled(c, h * 0.9f, col);
      break;
    case Icon::StepBack: {
      const float bar = s * 0.16f;
      dl->AddRectFilled(ImVec2(c.x - h, c.y - h), ImVec2(c.x - h + bar, c.y + h), col, 1.0f);
      dl->AddTriangleFilled(ImVec2(c.x + h, c.y - h), ImVec2(c.x + h, c.y + h), ImVec2(c.x - h + bar * 1.6f, c.y), col);
      break;
    }
    case Icon::StepForward: {
      const float bar = s * 0.16f;
      dl->AddRectFilled(ImVec2(c.x + h - bar, c.y - h), ImVec2(c.x + h, c.y + h), col, 1.0f);
      dl->AddTriangleFilled(ImVec2(c.x - h, c.y - h), ImVec2(c.x - h, c.y + h), ImVec2(c.x + h - bar * 1.6f, c.y), col);
      break;
    }
    case Icon::Folder: {
      const ImVec2 a(c.x - h, c.y - h * 0.55f);
      dl->AddRectFilled(ImVec2(a.x, a.y - h * 0.25f), ImVec2(c.x - h * 0.1f, a.y + h * 0.2f), col, 2.0f);
      dl->AddRectFilled(a, ImVec2(c.x + h, c.y + h * 0.75f), col, 2.0f);
      break;
    }
    case Icon::Up:
      dl->AddTriangleFilled(ImVec2(c.x, c.y - h * 0.6f), ImVec2(c.x + h * 0.8f, c.y + h * 0.4f), ImVec2(c.x - h * 0.8f, c.y + h * 0.4f), col);
      break;
    case Icon::Down:
      dl->AddTriangleFilled(ImVec2(c.x - h * 0.8f, c.y - h * 0.4f), ImVec2(c.x + h * 0.8f, c.y - h * 0.4f), ImVec2(c.x, c.y + h * 0.6f), col);
      break;
    case Icon::Left:
      dl->AddTriangleFilled(ImVec2(c.x - h * 0.6f, c.y), ImVec2(c.x + h * 0.4f, c.y - h * 0.8f), ImVec2(c.x + h * 0.4f, c.y + h * 0.8f), col);
      break;
    case Icon::Right:
      dl->AddTriangleFilled(ImVec2(c.x + h * 0.6f, c.y), ImVec2(c.x - h * 0.4f, c.y + h * 0.8f), ImVec2(c.x - h * 0.4f, c.y - h * 0.8f), col);
      break;
    case Icon::Reset: {
      // A circular arrow, counter-clockwise, with its head at the top.
      const float r = h * 0.8f;
      dl->PathArcTo(c, r, -1.2f, 4.0f, 16);
      dl->PathStroke(col, 0, 1.6f);
      const ImVec2 tip(c.x + r * std::cos(-1.2f), c.y + r * std::sin(-1.2f));
      dl->AddTriangleFilled(ImVec2(tip.x - h * 0.45f, tip.y - h * 0.35f), ImVec2(tip.x + h * 0.4f, tip.y - h * 0.45f),
                            ImVec2(tip.x + h * 0.05f, tip.y + h * 0.4f), col);
      break;
    }
    case Icon::Lock: {
      // A padlock: the shackle's arch over a body.
      const float bw = h * 0.75f, top = c.y - h * 0.05f;
      dl->PathArcTo(ImVec2(c.x, top - h * 0.05f), h * 0.45f, static_cast<float>(oi::kPi), static_cast<float>(oi::kTwoPi), 12);
      dl->PathStroke(col, 0, 1.6f);
      dl->AddLine(ImVec2(c.x - h * 0.45f, top - h * 0.05f), ImVec2(c.x - h * 0.45f, top), col, 1.6f);
      dl->AddLine(ImVec2(c.x + h * 0.45f, top - h * 0.05f), ImVec2(c.x + h * 0.45f, top), col, 1.6f);
      dl->AddRectFilled(ImVec2(c.x - bw, top), ImVec2(c.x + bw, c.y + h * 0.85f), col, 1.5f);
      break;
    }
    case Icon::Panel: {
      // A window with a column on its right: the drawer.
      const float w = h * 1.0f, hh = h * 0.8f;
      dl->AddRect(ImVec2(c.x - w, c.y - hh), ImVec2(c.x + w, c.y + hh), col, 2.0f, 0, 1.6f);
      dl->AddRectFilled(ImVec2(c.x + w * 0.25f, c.y - hh), ImVec2(c.x + w, c.y + hh), col, 2.0f, ImDrawFlags_RoundCornersRight);
      break;
    }
    case Icon::Menu:
      for (int i = -1; i <= 1; ++i) {
        const float y = c.y + static_cast<float>(i) * h * 0.6f;
        dl->AddLine(ImVec2(c.x - h * 0.8f, y), ImVec2(c.x + h * 0.8f, y), col, 1.8f);
      }
      break;
    case Icon::Close:
      dl->AddLine(ImVec2(c.x - h * 0.7f, c.y - h * 0.7f), ImVec2(c.x + h * 0.7f, c.y + h * 0.7f), col, 1.6f);
      dl->AddLine(ImVec2(c.x - h * 0.7f, c.y + h * 0.7f), ImVec2(c.x + h * 0.7f, c.y - h * 0.7f), col, 1.6f);
      break;
    case Icon::Plus:
      dl->AddLine(ImVec2(c.x - h * 0.8f, c.y), ImVec2(c.x + h * 0.8f, c.y), col, 1.8f);
      dl->AddLine(ImVec2(c.x, c.y - h * 0.8f), ImVec2(c.x, c.y + h * 0.8f), col, 1.8f);
      break;
    case Icon::Eye: {
      // Almond outline with a pupil.
      const int n = 16;
      ImVec2 pts[2 * n];
      for (int i = 0; i < n; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(n - 1);
        const float x = c.x - h + t * s;
        const float y = h * 0.6f * std::sin(t * static_cast<float>(oi::kPi));
        pts[i] = ImVec2(x, c.y - y);
        pts[2 * n - 1 - i] = ImVec2(x, c.y + y);
      }
      dl->AddPolyline(pts, 2 * n, col, ImDrawFlags_Closed, 1.5f);
      dl->AddCircleFilled(c, h * 0.32f, col);
      break;
    }
  }
}

bool icon_button(const char* id, Icon icon, const char* label, Tone tone, bool enabled, float height, float min_width) {
  using namespace color;
  if (height <= 0) height = ImGui::GetFrameHeight();
  const bool has_label = label && label[0];
  const ImVec2 ts = has_label ? ImGui::CalcTextSize(label) : ImVec2(0, 0);
  const float icon_size = icon == Icon::None ? 0.0f : std::round(height * (label && label[0] ? 0.36f : 0.46f));
  const float pad = std::round(height * 0.4f);
  float w = has_label ? pad + icon_size + (icon_size > 0 ? height * 0.25f : 0) + ts.x + pad : height;
  if (w < min_width) w = min_width;

  ImGui::PushID(id);
  ImGui::BeginDisabled(!enabled);
  const bool pressed = ImGui::InvisibleButton("##b", ImVec2(w, height));
  ImGui::EndDisabled();
  const bool hovered = ImGui::IsItemHovered();
  const bool held = ImGui::IsItemActive();
  ImGui::PopID();

  ImU32 bg = kField;
  ImU32 fg = kText;
  switch (tone) {
    case Tone::Primary:
      bg = held ? kAccentActive : hovered ? kAccentHover : kAccent;
      fg = kOnAccent;
      break;
    case Tone::Danger:
      bg = held ? kBad : hovered ? kRecordHover : kRecord;
      fg = rgb(0xFFFFFF);
      break;
    case Tone::Neutral:
      bg = held ? kFieldActive : hovered ? kFieldHover : kField;
      break;
    case Tone::Ghost:
      bg = held ? kFieldActive : hovered ? kFieldHover : rgb(0, 0);
      break;
  }
  if (!enabled) {
    bg = tone == Tone::Ghost ? rgb(0, 0) : kField;
    fg = kTextFaint;
  }
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 a = ImGui::GetItemRectMin();
  const ImVec2 b = ImGui::GetItemRectMax();
  dl->AddRectFilled(a, b, bg, ImGui::GetStyle().FrameRounding);
  const float content = icon_size + (has_label ? (icon_size > 0 ? height * 0.25f : 0) + ts.x : 0);
  float x = has_label ? a.x + (w - content) * 0.5f : a.x + w * 0.5f - icon_size * 0.5f;
  const float cy = (a.y + b.y) * 0.5f;
  if (icon != Icon::None) {
    draw_icon(dl, icon, ImVec2(x + icon_size * 0.5f, cy), icon_size, fg);
    x += icon_size + height * 0.25f;
  }
  if (has_label) dl->AddText(ImVec2(x, cy - ts.y * 0.5f), fg, label);
  return pressed && enabled;
}

void pill(const char* text, ImU32 dot, bool pulsing) {
  using namespace color;
  const ImVec2 ts = ImGui::CalcTextSize(text);
  const float h = ImGui::GetFrameHeight();
  const float r = h * 0.16f;
  const ImVec2 size(h * 0.45f + r * 2 + 8 + ts.x + h * 0.45f, h);
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImGui::Dummy(size);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec4 d = vec(dot);
  dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), ImGui::ColorConvertFloat4ToU32(ImVec4(d.x, d.y, d.z, 0.14f)),
                    h * 0.5f);
  const ImVec2 dc(a.x + h * 0.45f + r, a.y + h * 0.5f);
  if (pulsing) {
    dl->AddCircleFilled(dc, r * (1.6f + pulse() * 0.8f), ImGui::ColorConvertFloat4ToU32(ImVec4(d.x, d.y, d.z, 0.25f)));
  }
  dl->AddCircleFilled(dc, r, dot);
  dl->AddText(ImVec2(dc.x + r + 8, a.y + (h - ts.y) * 0.5f), kText, text);
}

bool state_pill(const char* id, const char* text, ImU32 dot, bool stoppable, bool enabled) {
  using namespace color;
  const ImVec2 ts = ImGui::CalcTextSize(text);
  const float h = ImGui::GetFrameHeight();
  const float r = h * 0.16f;
  const ImVec2 size(h * 0.45f + r * 2 + 8 + ts.x + h * 0.45f, h);
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImGui::PushID(id);
  ImGui::BeginDisabled(!enabled || !stoppable);
  const bool clicked = ImGui::InvisibleButton("##state", size);
  ImGui::EndDisabled();
  const bool hot = stoppable && enabled && ImGui::IsItemHovered();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec4 d = vec(dot);
  dl->AddRectFilled(a, ImVec2(a.x + size.x, a.y + size.y), ImGui::ColorConvertFloat4ToU32(ImVec4(d.x, d.y, d.z, hot ? 0.28f : 0.14f)), h * 0.5f);
  const ImVec2 dc(a.x + h * 0.45f + r, a.y + h * 0.5f);
  if (stoppable) {
    // A stop square where the dot is: the pill stops what it names.
    const float q = r * 1.25f;
    dl->AddRectFilled(ImVec2(dc.x - q, dc.y - q), ImVec2(dc.x + q, dc.y + q), dot, 2.0f);
  } else {
    dl->AddCircleFilled(dc, r, dot);
  }
  dl->AddText(ImVec2(dc.x + r + 8, a.y + (h - ts.y) * 0.5f), kText, text);
  ImGui::PopID();
  return clicked;
}

void dot_text(ImU32 dot, const char* fmt, ...) {
  char buf[256];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, args);
  va_end(args);
  // Text first, so the dot follows the line's text baseline (aligned next to framed controls).
  const float h = ImGui::GetTextLineHeight();
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + h * 0.5f + 6);
  ImGui::TextUnformatted(buf);
  const ImVec2 a = ImGui::GetItemRectMin();
  ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(a.x - 6 - h * 0.25f, a.y + h * 0.55f), h * 0.22f, dot);
}

void caption(const char* fmt, ...) {
  char buf[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, args);
  va_end(args);
  ImGui::PushFont(fonts().small);
  ImGui::PushStyleColor(ImGuiCol_Text, color::kTextDim);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted(buf);
  ImGui::PopTextWrapPos();
  ImGui::PopStyleColor();
  ImGui::PopFont();
}

namespace {
std::vector<ImU32> g_card_accents;  // the open cards' accents (cards nest)
}

void begin_card(const char* id, float height, ImU32 accent) {
  g_card_accents.push_back(accent);
  const ImU32 bg = accent ? color::kPanel : color::kCard;  // a darker gray: the accent is only the bar
  ImGui::PushStyleColor(ImGuiCol_ChildBg, bg);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14, 12));
  ImGui::BeginChild(id, ImVec2(0, height),
                    ImGuiChildFlags_AlwaysUseWindowPadding | (height <= 0 ? ImGuiChildFlags_AutoResizeY : 0));
}

void end_card() {
  const ImU32 accent = g_card_accents.empty() ? 0 : g_card_accents.back();
  if (!g_card_accents.empty()) g_card_accents.pop_back();
  if (accent) {
    const ImVec2 p = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
    ImGui::GetWindowDrawList()->AddRectFilled(p, ImVec2(p.x + 3, p.y + s.y), (accent & ~IM_COL32_A_MASK) | (140u << IM_COL32_A_SHIFT));  // subdued
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();
}

void card_title(const char* text) {
  ImGui::PushFont(fonts().title);
  ImGui::TextUnformatted(text);
  ImGui::PopFont();
}

void group_header(const char* text, bool first) {
  if (!first) ImGui::Dummy(ImVec2(0, 8));
  std::string upper = text;
  for (char& c : upper) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
  ImGui::PushFont(fonts().small);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  // Letter-spaced, so it reads as a label rather than an item.
  float x = p.x;
  for (const char& c : upper) {
    const char ch[2] = {c, 0};
    dl->AddText(ImVec2(x, p.y), color::kText, ch);
    x += ImGui::CalcTextSize(ch).x + 1.2f;
  }
  const float h = ImGui::GetTextLineHeight();
  const float right = p.x + ImGui::GetContentRegionAvail().x;
  if (x + 10 < right) dl->AddLine(ImVec2(x + 8, p.y + h * 0.55f), ImVec2(right, p.y + h * 0.55f), color::kTextFaint);
  ImGui::Dummy(ImVec2(x - p.x, h));
  ImGui::PopFont();
  ImGui::Dummy(ImVec2(0, 2));
}

void tooltip(const char* fmt, ...) {
  char buf[1024];
  va_list args;
  va_start(args, fmt);
  std::vsnprintf(buf, sizeof buf, fmt, args);
  va_end(args);
  // A hover hint waits a moment (kTooltipDelay) so it doesn't flash as the pointer passes over a control: the delay counts from the
  // first frame this same hint was asked for without a break. Right after another hint (kTooltipWarm), the next shows at once, as in
  // menus and toolbars. Whoever hovers decides when to ask; this only decides when it is shown.
  {
    constexpr double kTooltipDelay = 0.5, kTooltipWarm = 0.4;
    static std::size_t last_hash = 0;
    static int last_frame = -10;
    static double started = 0, last_shown = -10;
    const double now = ImGui::GetTime();
    const std::size_t hash = std::hash<std::string>{}(buf);
    if (hash != last_hash || ImGui::GetFrameCount() != last_frame + 1) {
      started = now;  // a new hint, or the pointer left and came back
      if (now - last_shown < kTooltipWarm) started = now - kTooltipDelay;
    }
    last_hash = hash;
    last_frame = ImGui::GetFrameCount();
    if (now - started < kTooltipDelay) return;
    last_shown = now;
  }
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
  if (ImGui::BeginTooltip()) {
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 24.0f);
    ImGui::TextUnformatted(buf);
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
  }
  ImGui::PopStyleVar();
}

bool toggle(const char* id, bool on, bool enabled) {
  using namespace color;
  const float h = ImGui::GetTextLineHeight();
  const float w = h * 1.9f;
  ImGui::PushID(id);
  ImGui::BeginDisabled(!enabled);
  const bool pressed = ImGui::InvisibleButton("##toggle", ImVec2(w, h));
  ImGui::EndDisabled();
  const bool hovered = ImGui::IsItemHovered();
  ImGui::PopID();
  const ImVec2 a = ImGui::GetItemRectMin();
  const ImVec2 b = ImGui::GetItemRectMax();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  // Off, the track is lighter than a field, so it shows on one (a list in a frame).
  const ImU32 track = !enabled ? (on ? alpha(kAccent, 90) : kFieldHover)
                      : on     ? (hovered ? kAccentHover : kAccent)
                               : (hovered ? rgb(0x4A5263) : kFieldActive);
  dl->AddRectFilled(a, b, track, h * 0.5f);
  if (!on) dl->AddRect(a, b, kTextFaint, h * 0.5f, 0, 1.0f);
  const float r = h * 0.5f - 2.5f;
  const ImVec2 knob(on ? b.x - h * 0.5f : a.x + h * 0.5f, (a.y + b.y) * 0.5f);
  dl->AddCircleFilled(knob, r, enabled ? kText : kTextFaint);
  return pressed && enabled;
}

bool option_row(const char* id, const char* title, const char* description, bool selected, bool enabled) {
  using namespace color;
  ImFont* small = fonts().small;
  const float title_h = ImGui::GetTextLineHeight();
  const float desc_h = small->FontSize * ImGui::GetIO().FontGlobalScale;
  const float h = title_h + desc_h + 16;
  ImGui::PushID(id);
  ImGui::BeginDisabled(!enabled);
  const bool pressed = ImGui::InvisibleButton("##opt", ImVec2(ImGui::GetContentRegionAvail().x, h));
  ImGui::EndDisabled();
  const bool hovered = ImGui::IsItemHovered();
  ImGui::PopID();
  const ImVec2 a = ImGui::GetItemRectMin();
  const ImVec2 b = ImGui::GetItemRectMax();
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float rounding = ImGui::GetStyle().FrameRounding;
  if (selected) {
    dl->AddRectFilled(a, b, rgb(0x4C8DFF, 38), rounding);
    dl->AddRect(a, b, rgb(0x4C8DFF, 160), rounding, 0, 1.2f);
  } else if (hovered && enabled) {
    dl->AddRectFilled(a, b, kFieldHover, rounding);
  }
  // Radio mark.
  const float r = 6.0f;
  const ImVec2 rc(a.x + 14 + r, (a.y + b.y) * 0.5f);
  dl->AddCircle(rc, r, selected ? kAccent : kTextFaint, 0, 1.5f);
  if (selected) dl->AddCircleFilled(rc, r * 0.5f, kAccent);
  const float tx = rc.x + r + 12;
  dl->AddText(ImVec2(tx, a.y + 8), enabled ? kText : kTextFaint, title);
  dl->AddText(small, desc_h, ImVec2(tx, a.y + 8 + title_h + 1), enabled ? kTextDim : kTextFaint, description);
  return pressed && enabled;
}

}  // namespace ui
