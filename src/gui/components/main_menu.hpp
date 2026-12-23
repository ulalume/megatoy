#pragma once

#include "gui/menu_row.hpp"

#include <array>

struct ImGuiDockNode;

namespace ui {

struct UiContext;

/// The menus after the app's own, as the system's menu bar and the menu button
/// list them.
struct MainMenu {
  const char *title;
  const char *icon;
  MenuRows (*rows)(UiContext &ctx);
};
extern const std::array<MainMenu, 3> kMainMenus;

/// The menu button, `size` square at the cursor, and the menus it opens.
void render_main_menu_button(UiContext &ctx, float size);

/// The menu button at the left of `node`'s tabs.
void render_main_menu_tab_button(UiContext &ctx, ImGuiDockNode *node);

/// What the menus do each frame, wherever they are shown: their shortcuts,
/// the system's menu bar's choices, and the dialogs they open.
void render_main_menu(UiContext &ctx);

} // namespace ui
