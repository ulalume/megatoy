#pragma once

struct ImGuiDockNode;

namespace ui {

struct UiContext;

/// Whether the app's menus are in the system's menu bar, leaving no menu
/// button to draw.
bool main_menu_is_native();

/// The menu button, `size` square at the cursor, and the menus it opens.
void render_main_menu_button(UiContext &ctx, float size);

/// The menu button at the left of `node`'s tabs.
void render_main_menu_tab_button(UiContext &ctx, ImGuiDockNode *node);

/// What the menus do each frame, wherever they are shown: their shortcuts,
/// the system's menu bar's choices, and the dialogs they open.
void render_main_menu(UiContext &ctx);

} // namespace ui
