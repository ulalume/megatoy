#pragma once

#include "gui/components/centred_glyph.hpp"

#include <imgui.h>
#include <imgui_internal.h>

namespace ui {

/**
 * A button a frame high and square at the cursor, drawn as a tab: rounded,
 * filled as the shown tab while `shown`, lit under the pointer otherwise,
 * with `icon` in its middle in `icon_color`, the text's by default. While
 * `held` it is filled in the selected colour and takes no presses. Taken as
 * it goes down, as a tab is. Returns whether it was pressed.
 */
inline bool tab_style_button(const char *id, const char *icon,
                             bool shown = false, bool held = false,
                             ImU32 icon_color = 0) {
  const float size = ImGui::GetFrameHeight();
  const ImVec2 extent(size, size);
  bool pressed = false;
  if (held) {
    ImGui::Dummy(extent);
  } else {
    pressed =
        ImGui::InvisibleButton(id, extent, ImGuiButtonFlags_PressedOnClick);
  }
  const ImU32 fill =
      ImGui::GetColorU32(held                     ? ImGuiCol_HeaderActive
                         : shown                  ? ImGuiCol_TabSelected
                         : ImGui::IsItemHovered() ? ImGuiCol_TabHovered
                                                  : ImGuiCol_Tab);
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  ImGui::GetWindowDrawList()->AddRectFilled(min, max, fill,
                                            ImGui::GetStyle().TabRounding);
  draw_centred_glyph(icon, min, max,
                     icon_color != 0 ? icon_color
                                     : ImGui::GetColorU32(ImGuiCol_Text));
  return pressed;
}

} // namespace ui
