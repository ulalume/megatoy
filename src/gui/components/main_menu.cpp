#include "main_menu.hpp"

#include "about_dialog.hpp"
#include "app/file_prompts.hpp"
#include "app/save_actions.hpp"
#include "changelog_dialog.hpp"
#include "gui/components/folded_tab_button.hpp"
#include "gui/components/footer_bar.hpp"
#include "gui/components/menu_builder.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/image/picture.hpp"
#include "gui/native_menu.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "patches/save_controls.hpp"
#include "platform/platform_config.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <imgui.h>
#include <imgui_internal.h>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

namespace ui {

namespace {

void file_menu_items(MenuBuilder &menu, MainMenuContext &context,
                     const patches::SaveControls &controls) {
  const ImGuiIO &io = ImGui::GetIO();
  auto &session = context.patch_session;
  const bool is_user_patch = controls.saves_in_place;
  const bool save_disabled = !controls.save_enabled;
  const bool mac_behavior = io.ConfigMacOSXBehaviors;
  // The browser keeps Ctrl+N for a new window of its own.
  const char *new_shortcut = megatoy::platform::is_web()
                                 ? nullptr
                                 : (mac_behavior ? "Cmd+N" : "Ctrl+N");
  if (menu.item("New Patch", new_shortcut) && context.new_patch) {
    context.new_patch();
  }
  menu.separator();

  const char *save_shortcut = mac_behavior ? "Cmd+S" : "Ctrl+S";
#if defined(MEGATOY_PLATFORM_WEB)
  // The two ways out of the editor, as the patch tree names them. The
  // shortcuts offer the same two at the pointer, so neither row shows one.
  if (is_user_patch &&
      menu.item(controls.save_label, save_shortcut, false, !save_disabled)) {
    app::save_in_place(session);
  }
  if (const auto extension = download_format_menu(session)) {
    app::download_current_patch(session, *extension);
  }
  if (menu.item("Save to Browser Storage...")) {
    context.save_as.to_storage_requested = true;
  }
#else
  if (menu.item(controls.save_label, save_shortcut, false, !save_disabled)) {
    if (is_user_patch) {
      app::save_in_place(session);
    } else {
      context.save_as.requested = true;
    }
  }

  const char *save_as_shortcut = mac_behavior ? "Shift+Cmd+S" : "Shift+Ctrl+S";
  if (controls.show_save_as && menu.item("Save As...", save_as_shortcut)) {
    context.save_as.requested = true;
  }
#endif

  menu.separator();
  // The browser keeps Ctrl+W for closing its own tab.
  const char *close_shortcut = megatoy::platform::is_web()
                                   ? nullptr
                                   : (mac_behavior ? "Cmd+W" : "Ctrl+W");
  if (menu.item("Close Patch", close_shortcut) && context.close_patch) {
    context.close_patch();
  }

  {
    menu.separator();
    // In the browser a folder is copied in rather than referenced, so it
    // is labelled for what it does.
    const char *label = PreferenceManager::folder_add_is_import()
                            ? "Import Folder..."
                            : "Add Folder to Workspace...";
    if (menu.item(label)) {
      context.open_add_folder_dialog = true;
    }
    if (context.import_files && menu.item("Import Files...")) {
      context.import_files();
    }

    const auto &folders = context.preferences.workspace().folders();
    const bool has_removable_folder =
        std::any_of(folders.begin(), folders.end(), [&](const auto &folder) {
          return !context.preferences.workspace_folder_is_protected(
              folder.path);
        });
    const char *remove_label =
        megatoy::platform::is_web() ? "Delete Folder" : "Remove Folder";
    if (menu.begin_menu(remove_label, has_removable_folder)) {
      std::optional<std::filesystem::path> to_remove;
      for (const auto &folder : folders) {
        if (context.preferences.workspace_folder_is_protected(folder.path)) {
          continue;
        }
        if (menu.item(folder.path.string().c_str())) {
          to_remove = folder.path;
        }
      }
      menu.end_menu();
      if (to_remove && context.remove_workspace_folder) {
        context.remove_workspace_folder(*to_remove);
      }
    }
  }
}

void edit_menu_items(MenuBuilder &menu, MainMenuContext &context) {
  auto &session = context.patch_session;
  auto &history = context.history();
  const ImGuiIO &io = ImGui::GetIO();
  const bool mac_behavior = io.ConfigMacOSXBehaviors;
  const char *undo_shortcut = mac_behavior ? "Cmd+Z" : "Ctrl+Z";
  const char *redo_shortcut = mac_behavior ? "Cmd+Shift+Z" : "Ctrl+Shift+Z";

  // Named for the change it takes back or brings back, when there is one.
  const auto history_item = [&menu](std::string label, const char *icon,
                                    std::string_view change,
                                    const char *shortcut, bool enabled,
                                    const std::function<void()> &act) {
    if (enabled && !change.empty()) {
      label.append(" ");
      label.append(change);
    }
    if (menu.item(label.c_str(), shortcut, false, enabled, icon) && act) {
      act();
    }
  };
  history_item("Undo", ICON_MEGATOY_UNDO, history.undo_label(),
               undo_shortcut, history.can_undo(), context.undo);
  history_item("Redo", ICON_MEGATOY_REDO, history.redo_label(),
               redo_shortcut, history.can_redo(), context.redo);

  menu.separator();

  // The items name their target the way the undo entries above do, which
  // saves the menu a section heading.
  OperatorCommandContext operator_commands{
      session.current_patch().instrument, context.operator_edit(),
      context.operator_clipboard, context.begin_patch_history,
      context.commit_patch_history};
  operator_command_items(menu, operator_commands);
}

void view_menu_items(MenuBuilder &menu, MainMenuContext &context) {
  auto &ui_prefs = context.ui_prefs;

  if (context.gui.supports_fullscreen()) {
    bool fullscreen = context.gui.is_fullscreen();
    if (menu.item("Fullscreen", nullptr, fullscreen)) {
      context.gui.set_fullscreen(!fullscreen);
    }
    menu.separator();
  }

  // A switch for a panel, its icon in a column of its own so the titles
  // line up.
  const auto panel_item = [&menu](const char *icon, const char *title,
                                  bool shown) {
    return menu.item(title, nullptr, shown, true, icon);
  };
  if (panel_item(LIBRARY_ICON, LIBRARY_TITLE, ui_prefs.show_patch_selector)) {
    ui_prefs.show_patch_selector = !ui_prefs.show_patch_selector;
  }
  if (panel_item(PATCH_LAB_ICON, PATCH_LAB_TITLE, ui_prefs.show_patch_lab)) {
    toggle_shared_footer_panel(ui_prefs, ui_prefs.show_patch_lab);
  }
  if (panel_item(SOFT_KEYBOARD_ICON, SOFT_KEYBOARD_TITLE,
                 ui_prefs.show_midi_keyboard)) {
    toggle_shared_footer_panel(ui_prefs, ui_prefs.show_midi_keyboard);
  }
  if (panel_item(WAVEFORM_ICON, WAVEFORM_TITLE, ui_prefs.show_waveform)) {
    ui_prefs.show_waveform = !ui_prefs.show_waveform;
  }

  menu.separator();

  if (menu.item("Reset to Default Layout")) {
    // The views the layout has a place for are shown again, as at first.
    const UIPreferences defaults;
    ui_prefs.show_patch_selector = defaults.show_patch_selector;
    ui_prefs.show_patch_lab = defaults.show_patch_lab;
    ui_prefs.show_midi_keyboard = defaults.show_midi_keyboard;
    ui_prefs.show_waveform = defaults.show_waveform;
    context.gui.reset_layout();
  }
}

/// The menus after the app's own, as the system's menu bar and the menu
/// button list them.
constexpr const char *kMenuTitles[] = {"File", "Edit", "View"};
constexpr const char *kMenuIcons[] = {ICON_MEGATOY_FILE,
                                      ICON_MEGATOY_PEN_TO_SQUARE,
                                      ICON_MEGATOY_EYE};

void menu_items(std::size_t menu, MenuBuilder &builder,
                MainMenuContext &context) {
  switch (menu) {
  case 0: {
    auto &session = context.patch_session;
    file_menu_items(builder, context,
                    patches::save_controls(session, session.active_document()));
    break;
  }
  case 1:
    edit_menu_items(builder, context);
    break;
  default:
    view_menu_items(builder, context);
    break;
  }
}

/// What the system's menu bar asked for, done in the next frame.
struct NativeRequests {
  std::optional<std::pair<std::size_t, native_menu::Path>> chosen;
  bool about = false;
  bool change_log = false;
  bool settings = false;
};

NativeRequests &native_requests() {
  static NativeRequests requests;
  return requests;
}

bool uses_native_menu() {
  return megatoy::platform::is_desktop() && native_menu::available();
}

void install_native_menu(MainMenuContext &context) {
  static bool installed = false;
  if (installed || !uses_native_menu()) {
    return;
  }
  installed = true;
  native_menu::Hooks hooks;
  hooks.titles.assign(std::begin(kMenuTitles), std::end(kMenuTitles));
  hooks.rows = [&context](std::size_t menu) {
    NativeMenuBuilder builder;
    menu_items(menu, builder, context);
    return builder.take();
  };
  hooks.chosen = [](std::size_t menu, const native_menu::Path &path) {
    native_requests().chosen = std::make_pair(menu, path);
  };
  hooks.about = [] { native_requests().about = true; };
  hooks.change_log = [] { native_requests().change_log = true; };
  hooks.settings = [] { native_requests().settings = true; };
  native_menu::install(std::move(hooks));
}

/// Acts on what was chosen in the system's menu bar since the last frame.
void take_native_requests(MainMenuContext &context, bool &open_about) {
  NativeRequests requests = std::exchange(native_requests(), {});
  if (requests.chosen) {
    NativeMenuBuilder builder(requests.chosen->second);
    menu_items(requests.chosen->first, builder, context);
  }
  open_about = open_about || requests.about;
  if (requests.change_log) {
    context.open_change_log = true;
  }
  if (requests.settings) {
    context.open_preferences = true;
  }
}

/// The menu button's three lines, in the middle of `min` to `max`.
void draw_menu_glyph(ImDrawList *draw_list, ImVec2 min, ImVec2 max,
                     ImU32 color) {
  const float width = ui::scale::px(14.0f);
  const float gap = ui::scale::px(4.0f);
  const float thickness = ui::scale::px(1.5f);
  const float left = std::round((min.x + max.x - width) * 0.5f);
  const float middle = std::round((min.y + max.y) * 0.5f);
  for (int line = -1; line <= 1; ++line) {
    const float y = middle + gap * static_cast<float>(line);
    draw_list->AddRectFilled(ImVec2(left, y - thickness * 0.5f),
                             ImVec2(left + width, y + thickness * 0.5f),
                             color);
  }
}

/// The app's own menu in the menu button's popup, the app's icon before its
/// name: the row keeps the icon's room in spaces, and the icon is drawn over
/// them. Closed by ui::end_menu when it returns true.
bool begin_app_menu() {
  ImGuiWindow *window = ImGui::GetCurrentWindow();
  const ImVec2 at(window->DC.CursorPos.x,
                  window->DC.CursorPos.y + window->DC.CurrLineTextBaseOffset);
  const float size = ImGui::GetFontSize();
  const std::string room(
      static_cast<std::size_t>(std::ceil(size / ImGui::CalcTextSize(" ").x)),
      ' ');
  const bool open = ui::begin_menu("megatoy", true, room.c_str());
  if (const ImTextureID icon = ui::app_icon(); icon != ImTextureID{}) {
    const ImVec2 min(at.x + window->DC.MenuColumns.OffsetIcon, at.y);
    window->DrawList->AddImage(icon, min, ImVec2(min.x + size, min.y + size));
  }
  return open;
}

/// The menu button's popup, one wherever the button stands.
ImGuiID menu_popup_id() {
  static const ImGuiID id = ImHashStr("##main_menu");
  return id;
}

/// The app's menus in the popup the menu button opens: the app's own, then
/// File, Edit and View.
void render_menu_popup(MainMenuContext &context, bool &open_about) {
  ImGuiMenuBuilder imgui;
  MenuBuilder &builder = imgui;
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, ui::list_row_spacing());
  if (begin_app_menu()) {
    if (builder.item("About megatoy")) {
      open_about = true;
    }
    if (builder.item("Change Log...")) {
      context.open_change_log = true;
    }
    if (context.gui.supports_quit()) {
      builder.separator();
      if (builder.item("Quit", "Alt+F4")) {
        context.exit_requested = true;
      }
    }
    ui::end_menu();
  }
  for (std::size_t menu = 0; menu < std::size(kMenuTitles); ++menu) {
    if (ui::begin_menu(kMenuTitles[menu], true, kMenuIcons[menu])) {
      menu_items(menu, builder, context);
      ui::end_menu();
    }
  }
  ImGui::PopStyleVar();
}

/// Whether About was chosen in the menu button's popup this frame.
bool &about_from_popup() {
  static bool chosen = false;
  return chosen;
}

/// The popup under the button from `min` to `max`, opened by it.
void menu_popup_below(MainMenuContext &context, ImVec2 min, ImVec2 max) {
  if (!ImGui::IsPopupOpen(menu_popup_id(), ImGuiPopupFlags_None)) {
    return;
  }
  ImGui::SetNextWindowPos(ImVec2(min.x, max.y));
  if (ImGui::BeginPopupEx(menu_popup_id(),
                          ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoTitleBar |
                              ImGuiWindowFlags_NoSavedSettings)) {
    render_menu_popup(context, about_from_popup());
    ImGui::EndPopup();
  }
}

void handle_menu_shortcuts(MainMenuContext &context) {
  const ImGuiIO &io = ImGui::GetIO();
  auto &session = context.patch_session;
  const auto controls =
      patches::save_controls(session, session.active_document());
  // Not gated on supports_quit(): saving has nothing to do with whether
  // the platform can be quit, and on the web that gate never opens.
  if (controls.save_enabled) {
    const bool primary_modifier = (io.KeyCtrl || io.KeySuper) && !io.KeyShift;
    if (primary_modifier && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
      if (controls.saves_in_place) {
        app::save_in_place(session);
      } else {
        context.save_as.requested = true;
      }
    }
  }
  const bool save_as_modifier = (io.KeyCtrl || io.KeySuper) && io.KeyShift;
  if (save_as_modifier && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
    context.save_as.requested = true;
  }
}

} // namespace

bool main_menu_is_native() { return uses_native_menu(); }

void render_main_menu_button(MainMenuContext &context, float size) {
  if (uses_native_menu()) {
    return;
  }
  const bool open = ImGui::IsPopupOpen(menu_popup_id(), ImGuiPopupFlags_None);
  if (ImGui::Selectable("##main_menu_button", open,
                        ImGuiSelectableFlags_NoAutoClosePopups,
                        ImVec2(size, size)) &&
      !open) {
    ImGui::OpenPopupEx(menu_popup_id());
  }
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  draw_menu_glyph(ImGui::GetWindowDrawList(), min, max,
                  ImGui::GetColorU32(ImGuiCol_Text));
  if (ImGui::IsItemHovered() && !open) {
    ImGui::SetTooltip("Menu");
  }
  menu_popup_below(context, min, max);
}

void render_main_menu_tab_button(MainMenuContext &context,
                                 ImGuiDockNode *node) {
  if (uses_native_menu()) {
    return;
  }
  static bool open_at_press = false;
  const auto button =
      tab_bar_button(node, "##main_menu_tab", "", "Menu",
                     ImGuiTabItemFlags_Leading, unshown_tab_height(), false);
  if (!button) {
    return;
  }
  draw_menu_glyph(node->HostWindow->DrawList, button->min, button->max,
                  ImGui::GetColorU32(ImGuiCol_Text));
  open_popup_from(*button, menu_popup_id(), open_at_press);
  menu_popup_below(context, button->min, button->max);
}

void render_main_menu(MainMenuContext &context) {
  install_native_menu(context);
  bool open_about = std::exchange(about_from_popup(), false);
  take_native_requests(context, open_about);
  handle_menu_shortcuts(context);

  // The folder picker is modal, so it is opened after the menu closes.
  if (context.open_add_folder_dialog) {
    context.open_add_folder_dialog = false;
    auto sync = context.sync_workspace;
    request_add_workspace_folder(
        context.preferences,
        [sync]() {
          if (sync) {
            sync();
          }
        },
        context.confirm_replace_folders);
  }

  if (open_about) {
    open_about_dialog();
  }
  render_about_dialog(context.open_change_log);
  render_changelog_dialog(context.open_change_log);
}

} // namespace ui
