#pragma once

#include <imgui.h>
#include <imgui_internal.h>

namespace ui {

/**
 * ImGui::DockSpaceOverViewport, with the docks' tab bars drawn by megatoy:
 * their background, each tab's shape and the line under them, beneath the
 * labels ImGui draws. The tabs not shown stop short of the line and are
 * rounded all round; the shown one runs down to it.
 */
ImGuiID dock_space_over_viewport(ImGuiID dockspace_id,
                                 const ImGuiViewport *viewport);

/// Where a trailing button among `bar`'s tabs stands: right after them while
/// they leave room, as ImGui lays it out, but moved to the bar's end, the
/// trailing buttons after it to its right.
inline float trailing_tab_offset(const ImGuiTabBar &bar,
                                 const ImGuiTabItem &tab) {
  const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
  float after = 0.0f;
  for (const ImGuiTabItem &other : bar.Tabs) {
    if ((other.Flags & ImGuiTabItemFlags_Trailing) != 0 &&
        other.Offset > tab.Offset && other.Width > 0.0f) {
      after += other.Width + spacing;
    }
  }
  return ImMax(tab.Offset, bar.BarRect.GetWidth() - tab.Width - after);
}

/// Draws the button among the tabs with id `tab_id` with a fill only while
/// the pointer is over it.
void leave_button_unfilled(ImGuiID tab_id);

/// Draws nothing for the button among the tabs with id `tab_id`: it only
/// keeps room.
void leave_button_undrawn(ImGuiID tab_id);

/// Whether `node`'s tab bar is drawn as the focused node's.
bool tab_bar_lit(const ImGuiDockNode &node);

/// Keeps the tab bar of the dock node the current window is in drawn as the
/// focused node's.
void keep_tab_bar_lit();

/// Ends the frame's tab bars: sets the labels in the middle of the tabs not
/// shown, and the nodes kept lit in it are drawn so in the next. Called once
/// the windows are drawn.
void finish_tab_bars();

} // namespace ui
