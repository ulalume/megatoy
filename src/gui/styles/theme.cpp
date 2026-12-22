#include "theme.hpp"
#include "gui/app_window.hpp"
#include "megatoy_dark.hpp"

#include <imgui.h>

namespace ui::styles {
namespace {

ThemeId g_current_theme = ThemeId::Megatoy;

/// ImGui's own light or dark colors, and megatoy's to go with them.
void apply_imgui_colors(bool light) {
  light ? ImGui::StyleColorsLight() : ImGui::StyleColorsDark();
  const ImVec4 *imgui = ImGui::GetStyle().Colors;
  const auto set = [light](MegatoyCol col, const ImVec4 &in_dark,
                           const ImVec4 &in_light) {
    mutable_style().colors[static_cast<int>(col)] = light ? in_light : in_dark;
  };
  set(MegatoyCol::StatusSuccess, {0.34f, 0.76f, 0.38f, 1.0f},
      {0.16f, 0.55f, 0.20f, 1.0f});
  set(MegatoyCol::StatusError, {0.92f, 0.32f, 0.32f, 1.0f},
      {0.75f, 0.20f, 0.20f, 1.0f});
  set(MegatoyCol::StatusWarning, {0.98f, 0.65f, 0.22f, 1.0f},
      {0.95f, 0.55f, 0.15f, 1.0f});
  set(MegatoyCol::TextMuted, {0.60f, 0.60f, 0.60f, 1.0f},
      {0.35f, 0.35f, 0.40f, 1.0f});
  set(MegatoyCol::TextHighlight, {0.98f, 0.85f, 0.30f, 1.0f},
      {0.20f, 0.40f, 0.70f, 1.0f});
  set(MegatoyCol::TextOnWhiteKey, {0.18f, 0.20f, 0.23f, 1.0f},
      {0.10f, 0.12f, 0.20f, 1.0f});
  set(MegatoyCol::TextOnBlackKey, {0.96f, 0.96f, 0.96f, 1.0f},
      {0.95f, 0.97f, 1.00f, 1.0f});
  set(MegatoyCol::PianoKeyBorder, {0.0f, 0.0f, 0.0f, 1.0f},
      imgui[ImGuiCol_Border]);
  set(MegatoyCol::PianoWhiteKey, {0.86f, 0.88f, 0.92f, 1.0f},
      {0.97f, 0.98f, 0.99f, 1.0f});
  set(MegatoyCol::PianoBlackKey, imgui[ImGuiCol_FrameBg],
      {0.10f, 0.12f, 0.20f, 1.0f});
  const ImVec4 &pressed = imgui[ImGuiCol_FrameBgActive];
  set(MegatoyCol::PianoWhiteKeyPressed, pressed, pressed);
  set(MegatoyCol::PianoBlackKeyPressed, pressed, pressed);
  set(MegatoyCol::ModalBg, imgui[ImGuiCol_PopupBg], imgui[ImGuiCol_PopupBg]);
  derive_widget_colors();
}

} // namespace

void apply_style(ThemeId id, float scale) {
  g_current_theme = id;
  if (ImGui::GetCurrentContext() == nullptr) {
    return;
  }

  ImGuiStyle &style = ImGui::GetStyle();
  style = ImGuiStyle();
  style.ScrollbarSize = 8;
  style.ScrollbarRounding = 0;
  style.ScrollbarPadding = 0;
  style.SeparatorTextBorderSize = 1;
  style.DragDropTargetBorderSize = 1;
  style.FramePadding = ImVec2(4, 6);
  style.DockingSeparatorSize = 8;
  style.TabBarBorderSize = kTabLineWidth;
  style.TabRounding = 7;
  // Tabs are told apart by their fill alone.
  style.TabBarOverlineSize = 0;
  // Whatever is disabled, a muted operator among them, fades as far in
  // every theme.
  style.DisabledAlpha = 0.2f;

  if (id == ThemeId::Megatoy) {
    megatoy_dark::apply();
  } else {
    apply_imgui_colors(id == ThemeId::ImGuiLight);
  }

  style.ScaleAllSizes(scale);
  style.FontScaleMain = scale;
}

ThemeId current_theme() { return g_current_theme; }

} // namespace ui::styles
