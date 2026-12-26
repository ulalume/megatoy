#pragma once

#include "gui/components/centred_glyph.hpp"
#include "gui/styles/megatoy_style.hpp"

#include <imgui.h>
#include <imgui_internal.h>

namespace ui {

/// The fill of a button drawn as a tab, the shown one's while `shown`.
inline ImU32 tab_style_fill(bool shown, bool hovered) {
  return ImGui::GetColorU32(shown     ? ImGuiCol_TabSelected
                            : hovered ? ImGuiCol_TabHovered
                                      : ImGuiCol_Tab);
}

/// The icon's colour on a button that is on or off, faint while off.
inline ImU32 switch_icon_color(bool on) {
  return on ? ImGui::GetColorU32(ImGuiCol_Text)
            : styles::color_u32(styles::MegatoyCol::TextMuted);
}

/// A button of `size` drawn as a tab, for the caller to draw on; taken as it
/// goes down, as a tab is. While `held` it is filled in the selected colour and
/// takes no presses. Returns whether it was pressed.
inline bool tab_style_item(const char *id, ImVec2 size, bool shown,
                           bool held = false) {
  bool pressed = false;
  if (held) {
    ImGui::Dummy(size);
  } else {
    pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_PressedOnClick);
  }
  ImGui::GetWindowDrawList()->AddRectFilled(
      ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
      held ? ImGui::GetColorU32(ImGuiCol_HeaderActive)
           : tab_style_fill(shown, ImGui::IsItemHovered()),
      ImGui::GetStyle().TabRounding);
  return pressed;
}

/// tab_style_item(), a frame high and square, with `icon` in its middle.
inline bool tab_style_button(const char *id, const char *icon,
                             const char *tooltip, bool shown = false,
                             bool held = false, ImU32 icon_color = 0) {
  const float size = ImGui::GetFrameHeight();
  const bool pressed = tab_style_item(id, ImVec2(size, size), shown, held);
  draw_centred_glyph(icon, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                     icon_color != 0 ? icon_color
                                     : ImGui::GetColorU32(ImGuiCol_Text));
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", tooltip);
  }
  return pressed;
}

} // namespace ui
