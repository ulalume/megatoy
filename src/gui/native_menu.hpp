#pragma once

#include "gui/menu_row.hpp"

#include <functional>
#include <string>
#include <vector>

namespace ui::native_menu {

struct Hooks {
  struct Menu {
    std::string title;
    /// Asked for as the menu opens.
    std::function<MenuRows()> rows;
  };
  /// The menus put in the bar after the app's own, in order.
  std::vector<Menu> menus;
  std::function<void()> about;
  std::function<void()> change_log;
  std::function<void()> settings;
  /// Given the action of what was chosen, while the system still has the menu
  /// open: to be done later.
  std::function<void(std::function<void()> action)> chosen;
};

/// Whether the system has a menu bar the app's menus go in.
bool available();

/// Puts the menus in the system's menu bar. Call once, after the window
/// exists.
void install(Hooks hooks);

/// Takes Cmd+W off the Window menu's Close, so the key reaches the app and
/// closes a panel or a patch instead of the window. Call once SDL's video is
/// up.
void release_close_window_shortcut();

} // namespace ui::native_menu
