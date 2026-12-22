#pragma once

#include "app/state.hpp"
#include "gui/components/operator_commands.hpp"
#include "gui/gui_manager.hpp"
#include "history/history_manager.hpp"
#include "patches/patch_session.hpp"
#include "preferences/preference_manager.hpp"
#include <functional>
#include <imgui_internal.h>

namespace ui {

struct MainMenuContext {
  /// The active document's undo history.
  std::function<history::HistoryManager &()> history;
  GuiManager &gui;
  PreferenceManager &preferences;
  PreferenceManager::UIPreferences &ui_prefs;
  bool &open_add_folder_dialog;
  /// Copy files chosen in the browser's file picker into My Patches. Absent
  /// outside the browser.
  std::function<void()> import_files;
  std::function<void()> sync_workspace;
  std::function<void(const std::filesystem::path &)> remove_workspace_folder;
  patches::PatchSession &patch_session;
  AppState::SaveAsState &save_as;
  std::function<void()> undo;
  std::function<void()> redo;
  /// The active document's operator selection.
  std::function<OperatorEditState &()> operator_edit;
  ym2612::OperatorClipboard &operator_clipboard;
  /// Opens and closes one undo step around an operator command.
  std::function<void(const std::string &label)> begin_patch_history;
  std::function<void()> commit_patch_history;
  /// Open an untitled patch in an editor.
  std::function<void()> new_patch;
  /// Close the active document, asking first when it has unsaved changes.
  std::function<void()> close_patch;
  /// Ask before a folder being added merges in the ones inside it.
  PreferenceManager::ConfirmReplace confirm_replace_folders;
  /// Raised to bring the preferences to the front.
  bool &open_preferences;
  bool &open_change_log;
  /// Raised to close the app.
  bool &exit_requested;
};

/// Whether the app's menus are in the system's menu bar, leaving no menu
/// button to draw.
bool main_menu_is_native();

/// The menu button, `size` square at the cursor, and the menus it opens.
void render_main_menu_button(MainMenuContext &context, float size);

/// The menu button at the left of `node`'s tabs.
void render_main_menu_tab_button(MainMenuContext &context,
                                 ImGuiDockNode *node);

/// What the menus do each frame, wherever they are shown: their shortcuts,
/// the system's menu bar's choices, and the dialogs they open.
void render_main_menu(MainMenuContext &context);

} // namespace ui
