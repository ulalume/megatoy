#pragma once

#include "gui/app_window.hpp"
#include "gui/components/tab_style_button.hpp"
#include "gui/tab_bar_lines.hpp"

#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>

namespace ui {

/// A button among a dock's tabs, as last drawn.
struct FoldedTabButton {
  bool hovered = false;
  /// Under the pointer, even while a popup blocks it.
  bool under_pointer = false;
  ImVec2 min;
  ImVec2 max;
};

/// Keeps the buttons at the left of `bar` in the order they are drawn, not the
/// one they first came in. Called right after the button is drawn, which the
/// bar keeps as its last tab drawn, moved with it.
inline void keep_leading_order(ImGuiTabBar &bar, ImGuiID id) {
  ImGuiTabItem *tab = ImGui::TabBarFindTabByID(&bar, id);
  if (tab == nullptr) {
    return;
  }
  ImGuiTabItem *after = tab;
  for (ImGuiTabItem *other = tab + 1; other < bar.Tabs.end(); ++other) {
    if ((other->Flags & ImGuiTabItemFlags_Leading) != 0 &&
        other->LastFrameVisible == ImGui::GetFrameCount() &&
        other->BeginOrder < tab->BeginOrder) {
      after = other;
    }
  }
  if (after == tab) {
    return;
  }
  std::rotate(tab, tab + 1, after + 1);
  bar.LastTabItemIdx = static_cast<ImS16>(bar.Tabs.index_from_ptr(after));
}

/// ImGui::TabItemButton() in a dock's tab bar, begun to be added to: `width`
/// wide, at its left with ImGuiTabItemFlags_Leading or at its right end with
/// ImGuiTabItemFlags_Trailing.
inline void add_tab_button(ImGuiTabBar &bar, const char *id,
                           ImGuiTabItemFlags placement, float width) {
  const ImGuiID tab_id = ImGui::GetID(id);
  if ((placement & ImGuiTabItemFlags_Trailing) != 0) {
    if (ImGuiTabItem *tab = ImGui::TabBarFindTabByID(&bar, tab_id)) {
      tab->Offset = trailing_tab_offset(bar, *tab);
    }
  }
  push_window_tab_padding();
  push_clear_tab_bar_colors();
  ImGui::SetNextItemWidth(width);
  ImGui::TabItemButton(id, placement | ImGuiTabItemFlags_NoTooltip);
  ImGui::PopStyleColor(kClearTabBarColorCount);
  ImGui::PopStyleVar();
  if ((placement & ImGuiTabItemFlags_Leading) != 0) {
    keep_leading_order(bar, tab_id);
  }
}

/// Draws a tab_style_button() among `node`'s tabs, placed as by
/// add_tab_button(). It does not take clicks itself: the caller reads them from
/// what this returns. Nothing when the node has no tab bar to add to.
inline std::optional<FoldedTabButton>
tab_bar_button(ImGuiDockNode *node, const char *id, const char *icon,
               const char *title, ImGuiTabItemFlags placement,
               bool shown = false,
               ImU32 icon_color = ImGui::GetColorU32(ImGuiCol_Text)) {
  if (node == nullptr || !ImGui::DockNodeBeginAmendTabBar(node)) {
    return std::nullopt;
  }
  const float size = ImGui::GetFrameHeight();
  add_tab_button(*node->TabBar, id, placement, size);
  const ImVec2 min(ImGui::GetItemRectMin().x,
                   unshown_tab_span(node->TabBar->BarRect).top);
  const FoldedTabButton button{
      ImGui::IsItemHovered(),
      ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup), min,
      ImVec2(min.x + size, min.y + size)};
  ImGui::GetWindowDrawList()->AddRectFilled(
      button.min, button.max, tab_style_fill(shown, button.hovered),
      ImGui::GetStyle().TabRounding);
  draw_centred_glyph(icon, button.min, button.max, icon_color);
  ImGui::DockNodeEndAmendTabBar();
  if (button.hovered) {
    ImGui::SetTooltip("%s", title);
  }
  return button;
}

/// Room `width` wide among `node`'s tabs, placed as by add_tab_button() or
/// after the tabs, with nothing drawn in it or taking the pointer. Returns its
/// tab's ID, 0 when there is no tab bar to add to.
inline ImGuiID tab_bar_spacer(ImGuiDockNode *node, const char *id,
                              ImGuiTabItemFlags placement, float width) {
  if (node == nullptr || width <= 0.0f ||
      !ImGui::DockNodeBeginAmendTabBar(node)) {
    return 0;
  }
  const ImGuiID tab_id = ImGui::GetID(id);
  ImGui::BeginDisabled();
  add_tab_button(*node->TabBar, id, placement, width);
  ImGui::EndDisabled();
  ImGui::DockNodeEndAmendTabBar();
  return tab_id;
}

/// A tab_bar_button() at the left of `node`'s tabs for what is `shown` or not.
inline std::optional<FoldedTabButton>
folded_tab_button(ImGuiDockNode *node, const char *id, const char *icon,
                  const char *title, bool shown) {
  return tab_bar_button(node, id, icon, title, ImGuiTabItemFlags_Leading, shown,
                        switch_icon_color(shown));
}

/// Whether a press on the button has just been let go over it. `pressed`
/// keeps, from one frame to the next, that the press began on it.
inline bool
folded_tab_button_clicked(const std::optional<FoldedTabButton> &button,
                          bool &pressed) {
  const bool hovered = button && button->hovered;
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    pressed = true;
  }
  if (!ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    return false;
  }
  const bool clicked = pressed && hovered;
  pressed = false;
  return clicked;
}

/// Opens the popup `popup_id` when a press on the button is let go, unless it
/// was open when the press began: that press closed it. `open_at_press` keeps
/// that from one frame to the next.
inline void open_popup_from(const FoldedTabButton &button, ImGuiID popup_id,
                            bool &open_at_press) {
  // Also through the open popup, so a press here while it is open is known
  // for the one that closes it.
  if (!button.under_pointer) {
    return;
  }
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    open_at_press = ImGui::IsPopupOpen(popup_id, ImGuiPopupFlags_None);
  }
  // On release, so the press is not taken for one outside the popup.
  if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && !open_at_press) {
    ImGui::OpenPopupEx(popup_id);
  }
}

} // namespace ui
