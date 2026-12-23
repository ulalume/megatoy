#pragma once

#include "gui/app_window.hpp"
#include "gui/components/centred_glyph.hpp"
#include "gui/tab_bar_lines.hpp"

#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>

namespace ui {

/// A folded view's button at the left of a dock's tabs, as last drawn.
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

/// Draws a button with `icon` among `node`'s tabs, placed as by
/// add_tab_button(), its title as a tooltip, with a fill of its own unless not
/// `filled`. It does not take clicks itself: the caller reads them from what
/// this returns. Nothing when the node has no tab bar to add to.
inline std::optional<FoldedTabButton>
tab_bar_button(ImGuiDockNode *node, const char *id, const char *icon,
               const char *title, ImGuiTabItemFlags placement, float width,
               bool filled = true) {
  if (node == nullptr || !ImGui::DockNodeBeginAmendTabBar(node)) {
    return std::nullopt;
  }
  if (!filled) {
    leave_button_unfilled(ImGui::GetID(id));
  }
  add_tab_button(*node->TabBar, id, placement, width);
  const FoldedTabButton button{
      ImGui::IsItemHovered(),
      ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup),
      ImGui::GetItemRectMin(), ImGui::GetItemRectMax()};
  // The icon in the middle of the fill, which stops as far above the line
  // as the tabs not shown do.
  const TabSpan span = unshown_tab_span(node->TabBar->BarRect);
  draw_centred_glyph(icon, ImVec2(button.min.x, span.top),
                     ImVec2(button.max.x, span.bottom));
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
  leave_button_undrawn(tab_id);
  ImGui::BeginDisabled();
  add_tab_button(*node->TabBar, id, placement, width);
  ImGui::EndDisabled();
  ImGui::DockNodeEndAmendTabBar();
  return tab_id;
}

/// A folded view's button at the left of `node`'s tabs, as wide as the tabs
/// beside it are tall, its fill drawn with theirs unless not `filled`.
inline std::optional<FoldedTabButton>
folded_tab_button(ImGuiDockNode *node, const char *id, const char *icon,
                  const char *title, bool filled = true) {
  return tab_bar_button(node, id, icon, title, ImGuiTabItemFlags_Leading,
                        unshown_tab_height(), filled);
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
