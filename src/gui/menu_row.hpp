#pragma once

#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace ui {

/// A row of a menu, drawn by ImGui or shown in the system's menu bar.
struct MenuRow {
  std::string label;
  /// Done once the menu is drawn, or in the next frame when it was chosen in
  /// the system's menu bar. It does nothing when it is no longer possible.
  std::function<void()> action;
  /// Shown beside the label: "Cmd+Shift+S".
  std::string shortcut;
  /// In a column of its own where ImGui draws it.
  const char *icon = nullptr;
  /// Says what the row needs while it is disabled.
  std::string hint;
  bool enabled = true;
  bool checked = false;
  /// A line instead of a row.
  bool separator = false;
  /// Opens `rows`.
  bool submenu = false;
  std::vector<MenuRow> rows;
};

using MenuRows = std::vector<MenuRow>;

inline MenuRow menu_separator() {
  MenuRow line;
  line.separator = true;
  return line;
}

inline void append(MenuRows &rows, MenuRows more) {
  std::move(more.begin(), more.end(), std::back_inserter(rows));
}

} // namespace ui
