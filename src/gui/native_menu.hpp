#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace ui::native_menu {

/// A row of a menu in the system's menu bar, or a submenu holding rows.
struct Item {
  std::string label;
  /// As ImGui shows it: "Cmd+Shift+S".
  std::string shortcut;
  /// Shown as the row's tooltip.
  std::string hint;
  bool enabled = true;
  bool checked = false;
  bool separator = false;
  bool is_menu = false;
  std::vector<Item> children;
};

/// Where a row stands: its index in each submenu down from a menu's top.
using Path = std::vector<std::size_t>;

struct Hooks {
  /// The menus put in the bar after the app's own, in order.
  std::vector<std::string> titles;
  /// The rows of the menu at `menu`, asked for as it opens.
  std::function<std::vector<Item>(std::size_t menu)> rows;
  /// A row was chosen in the menu at `menu`.
  std::function<void(std::size_t menu, const Path &path)> chosen;
  std::function<void()> about;
  std::function<void()> change_log;
  std::function<void()> settings;
};

/// Whether the system has a menu bar the app's menus go in.
bool available();

/// Puts the menus in the system's menu bar. Call once, after the window
/// exists.
void install(Hooks hooks);

} // namespace ui::native_menu
