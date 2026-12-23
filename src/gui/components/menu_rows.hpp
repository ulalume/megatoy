#pragma once

#include "gui/menu_row.hpp"
#include "gui/ui_scale.hpp"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <functional>
#include <imgui.h>
#include <imgui_internal.h>
#include <iterator>
#include <string>

namespace ui {

/// Space between the rows of the patch tree and between the items of a menu,
/// so the two stand as tall as each other.
inline float list_row_spacing() { return scale::px(14.0f); }

/// How much larger than the text a patch's instrument icon is drawn on its
/// list row.
inline constexpr float kPatchRowIconScale = 1.5f;

/// A patch's list row: a text line, the rows' spacing and more above and
/// below for its larger icon.
inline float patch_row_height() {
  return ImGui::GetTextLineHeight() + list_row_spacing() + scale::px(8.0f);
}

/// How wide a patch's icon is drawn on its list row.
inline float patch_row_icon_width() {
  return std::round(ImGui::GetFontSize() * kPatchRowIconScale);
}

/// BeginMenu, BeginPopup and BeginPopupContextItem with their items spaced
/// like list rows. Each that returns true is closed by end_menu or end_popup.
inline bool begin_menu(const char *label, bool enabled = true,
                       const char *icon = nullptr) {
  if (!ImGui::BeginMenuEx(label, icon, enabled)) {
    return false;
  }
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
  return true;
}

inline void end_menu() {
  ImGui::PopStyleVar();
  ImGui::EndMenu();
}

/// `rows` in a menu or popup already begun. The action of the one chosen is
/// put in `chosen`.
inline void draw_menu_rows(const MenuRows &rows,
                           std::function<void()> &chosen) {
  for (const MenuRow &row : rows) {
    if (row.separator) {
      ImGui::Separator();
    } else if (row.submenu) {
      if (begin_menu(row.label.c_str(), row.enabled, row.icon)) {
        draw_menu_rows(row.rows, chosen);
        end_menu();
      }
    } else {
      if (ImGui::MenuItemEx(row.label.c_str(), row.icon, row.shortcut.c_str(),
                            row.checked, row.enabled)) {
        chosen = row.action;
      }
      if (!row.enabled && !row.hint.empty() &&
          ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", row.hint.c_str());
      }
    }
  }
}

/// The same, doing what was chosen once all the rows are drawn.
inline void draw_menu_rows(const MenuRows &rows) {
  std::function<void()> chosen;
  draw_menu_rows(rows, chosen);
  if (chosen) {
    chosen();
  }
}

inline bool begin_popup(const char *id) {
  if (!ImGui::BeginPopup(id)) {
    return false;
  }
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
  return true;
}

inline bool begin_popup_context_item() {
  if (!ImGui::BeginPopupContextItem(nullptr)) {
    return false;
  }
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
  return true;
}

inline void end_popup() {
  ImGui::PopStyleVar();
  ImGui::EndPopup();
}

/// How tall a list of `items` rows spaced like list rows stands in a popup.
inline float list_popup_height(int items) {
  return (ImGui::GetFontSize() + list_row_spacing()) * items -
         list_row_spacing() + ImGui::GetStyle().WindowPadding.y * 2.0f;
}

/// BeginCombo with its list spaced like list rows, `max_height` tall before
/// it scrolls: eight rows when 0. Closed by end_combo when it returns true.
inline bool begin_combo(const char *label, const char *preview,
                        ImGuiComboFlags flags = 0, float max_height = 0.0f) {
  ImGui::SetNextWindowSizeConstraints(
      ImVec2(0.0f, 0.0f),
      ImVec2(FLT_MAX, max_height > 0.0f ? max_height : list_popup_height(8)));
  if (!ImGui::BeginCombo(label, preview, flags)) {
    return false;
  }
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
  return true;
}

inline void end_combo() {
  ImGui::PopStyleVar();
  ImGui::EndCombo();
}

/// A combo of `choices`, at least one, as `text` names them. `value` is what
/// `value_of` takes from one of them; the first is shown when it is of none.
/// Returns whether one was picked.
template <typename Value, typename Choices, typename Text,
          typename ValueOf = std::identity>
bool choice_combo(const char *label, Value &value, const Choices &choices,
                  Text text, ValueOf value_of = {}) {
  const auto name = [&text](const auto &choice) {
    return std::string(std::invoke(text, choice));
  };
  auto current = std::find_if(std::begin(choices), std::end(choices),
                              [&](const auto &choice) {
                                return std::invoke(value_of, choice) == value;
                              });
  if (current == std::end(choices)) {
    current = std::begin(choices);
  }
  if (!begin_combo(label, name(*current).c_str())) {
    return false;
  }
  bool picked = false;
  int row = 0;
  for (auto choice = std::begin(choices); choice != std::end(choices);
       ++choice) {
    // Two may have the same name.
    ImGui::PushID(row++);
    const bool selected = choice == current;
    if (ImGui::Selectable(name(*choice).c_str(), selected)) {
      current = choice;
      value = std::invoke(value_of, *choice);
      picked = true;
    }
    if (selected) {
      ImGui::SetItemDefaultFocus();
    }
    ImGui::PopID();
  }
  end_combo();
  return picked;
}

/// ImGui::Combo over `items`, its list spaced like list rows.
inline bool combo(const char *label, int *current, const char *const items[],
                  int count) {
  const char *preview =
      *current >= 0 && *current < count ? items[*current] : "";
  bool changed = false;
  if (begin_combo(label, preview)) {
    for (int i = 0; i < count; ++i) {
      ImGui::PushID(i);
      const bool selected = i == *current;
      if (ImGui::Selectable(items[i], selected)) {
        *current = i;
        changed = true;
      }
      if (selected) {
        ImGui::SetItemDefaultFocus();
      }
      ImGui::PopID();
    }
    end_combo();
  }
  return changed;
}

} // namespace ui
