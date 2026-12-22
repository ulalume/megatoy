#include "main_menu.hpp"

#include "about_dialog.hpp"
#include "app/document_actions.hpp"
#include "app/file_prompts.hpp"
#include "app/library_actions.hpp"
#include "app/save_actions.hpp"
#include "app/services.hpp"
#include "changelog_dialog.hpp"
#include "gui/components/folded_tab_button.hpp"
#include "gui/components/footer_bar.hpp"
#include "gui/components/menu_builder.hpp"
#include "gui/components/operator_commands.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/gui_manager.hpp"
#include "gui/image/picture.hpp"
#include "gui/native_menu.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/ui_context.hpp"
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
#include <utility>

namespace ui {

namespace {

void file_menu_items(MenuBuilder &menu, UiContext &ctx) {
  const ImGuiIO &io = ImGui::GetIO();
  auto &session = ctx.services.patch_session;
  const auto controls =
      patches::save_controls(session, session.active_document());
  auto &save_as = ctx.state.save_as_state;
  const bool is_user_patch = controls.saves_in_place;
  const bool save_disabled = !controls.save_enabled;
  const bool mac_behavior = io.ConfigMacOSXBehaviors;
  // The browser keeps Ctrl+N for a new window of its own.
  const char *new_shortcut = megatoy::platform::is_web()
                                 ? nullptr
                                 : (mac_behavior ? "Cmd+N" : "Ctrl+N");
  if (menu.item("New Patch", new_shortcut)) {
    app::new_patch(ctx);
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
    save_as.to_storage_requested = true;
  }
#else
  if (menu.item(controls.save_label, save_shortcut, false, !save_disabled)) {
    if (is_user_patch) {
      app::save_in_place(session);
    } else {
      save_as.requested = true;
    }
  }

  const char *save_as_shortcut = mac_behavior ? "Shift+Cmd+S" : "Shift+Ctrl+S";
  if (controls.show_save_as && menu.item("Save As...", save_as_shortcut)) {
    save_as.requested = true;
  }
#endif

  menu.separator();
  // The browser keeps Ctrl+W for closing its own tab.
  const char *close_shortcut = megatoy::platform::is_web()
                                   ? nullptr
                                   : (mac_behavior ? "Cmd+W" : "Ctrl+W");
  if (menu.item("Close Patch", close_shortcut)) {
    app::request_close_document(ctx, session.active_document_id());
  }

  {
    menu.separator();
    // In the browser a folder is copied in rather than referenced, so it
    // is labelled for what it does.
    const char *label = PreferenceManager::folder_add_is_import()
                            ? "Import Folder..."
                            : "Add Folder to Workspace...";
    if (menu.item(label)) {
      ctx.state.open_add_folder_dialog = true;
    }
#if defined(MEGATOY_PLATFORM_WEB)
    if (menu.item("Import Files...")) {
      app::request_files_import(ctx);
    }
#endif

    const auto &preferences = ctx.services.preference_manager;
    const auto &folders = preferences.workspace().folders();
    const bool has_removable_folder =
        std::any_of(folders.begin(), folders.end(), [&](const auto &folder) {
          return !preferences.workspace_folder_is_protected(folder.path);
        });
    const char *remove_label =
        megatoy::platform::is_web() ? "Delete Folder" : "Remove Folder";
    if (menu.begin_menu(remove_label, has_removable_folder)) {
      std::optional<std::filesystem::path> to_remove;
      for (const auto &folder : folders) {
        if (preferences.workspace_folder_is_protected(folder.path)) {
          continue;
        }
        if (menu.item(folder.path.string().c_str())) {
          to_remove = folder.path;
        }
      }
      menu.end_menu();
      if (to_remove) {
        app::request_workspace_folder_removal(ctx, *to_remove);
      }
    }
  }
}

OperatorCommandContext operator_commands(UiContext &ctx) {
  auto &session = ctx.services.patch_session;
  return {session.current_patch().instrument,
          ctx.view.document_ui(session.active_document_id()).operator_edit,
          ctx.state.operator_clipboard,
          [&ctx](const std::string &label) {
            // Empty merge key: two operator commands in a row stay two
            // separate undo steps.
            app::begin_change(ctx, label, {});
          },
          [&ctx]() { app::commit_change(ctx); }};
}

void edit_menu_items(MenuBuilder &menu, UiContext &ctx) {
  auto &history = ctx.services.history();
  const ImGuiIO &io = ImGui::GetIO();
  const bool mac_behavior = io.ConfigMacOSXBehaviors;
  const char *undo_shortcut = mac_behavior ? "Cmd+Z" : "Ctrl+Z";
  const char *redo_shortcut = mac_behavior ? "Cmd+Shift+Z" : "Ctrl+Shift+Z";

  // Named for the change it takes back or brings back, when there is one.
  const auto history_item = [&menu](std::string label, const char *icon,
                                    std::string_view change,
                                    const char *shortcut, bool enabled) {
    if (enabled && !change.empty()) {
      label.append(" ");
      label.append(change);
    }
    return menu.item(label.c_str(), shortcut, false, enabled, icon);
  };
  if (history_item("Undo", ICON_MEGATOY_UNDO, history.undo_label(),
                   undo_shortcut, history.can_undo())) {
    app::undo(ctx);
  }
  if (history_item("Redo", ICON_MEGATOY_REDO, history.redo_label(),
                   redo_shortcut, history.can_redo())) {
    app::redo(ctx);
  }

  menu.separator();

  // The items name their target the way the undo entries above do, which
  // saves the menu a section heading.
  auto commands = operator_commands(ctx);
  operator_command_items(menu, commands);
}

void view_menu_items(MenuBuilder &menu, UiContext &ctx) {
  auto &ui_prefs = ctx.state.prefs;

  if (ctx.gui.supports_fullscreen()) {
    bool fullscreen = ctx.gui.is_fullscreen();
    if (menu.item("Fullscreen", nullptr, fullscreen)) {
      ctx.gui.set_fullscreen(!fullscreen);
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
    ctx.gui.reset_layout();
  }
}

/// The menus after the app's own, as the system's menu bar and the menu
/// button list them.
constexpr const char *kMenuTitles[] = {"File", "Edit", "View"};
constexpr const char *kMenuIcons[] = {ICON_MEGATOY_FILE,
                                      ICON_MEGATOY_PEN_TO_SQUARE,
                                      ICON_MEGATOY_EYE};

void menu_items(std::size_t menu, MenuBuilder &builder, UiContext &ctx) {
  switch (menu) {
  case 0:
    file_menu_items(builder, ctx);
    break;
  case 1:
    edit_menu_items(builder, ctx);
    break;
  default:
    view_menu_items(builder, ctx);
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

void install_native_menu(UiContext &ctx) {
  static bool installed = false;
  if (installed || !main_menu_is_native()) {
    return;
  }
  installed = true;
  native_menu::Hooks hooks;
  hooks.titles.assign(std::begin(kMenuTitles), std::end(kMenuTitles));
  hooks.rows = [&ctx](std::size_t menu) {
    NativeMenuBuilder builder;
    menu_items(menu, builder, ctx);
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
void take_native_requests(UiContext &ctx, bool &open_about) {
  NativeRequests requests = std::exchange(native_requests(), {});
  if (requests.chosen) {
    NativeMenuBuilder builder(requests.chosen->second);
    menu_items(requests.chosen->first, builder, ctx);
  }
  open_about = open_about || requests.about;
  if (requests.change_log) {
    ctx.state.open_change_log = true;
  }
  if (requests.settings) {
    ctx.state.open_preferences = true;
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
void render_menu_popup(UiContext &ctx, bool &open_about) {
  ImGuiMenuBuilder imgui;
  MenuBuilder &builder = imgui;
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, ui::list_row_spacing());
  if (begin_app_menu()) {
    if (builder.item("About megatoy")) {
      open_about = true;
    }
    if (builder.item("Change Log...")) {
      ctx.state.open_change_log = true;
    }
    if (ctx.gui.supports_quit()) {
      builder.separator();
      if (builder.item("Quit", "Alt+F4")) {
        ctx.state.exit_requested = true;
      }
    }
    ui::end_menu();
  }
  for (std::size_t menu = 0; menu < std::size(kMenuTitles); ++menu) {
    if (ui::begin_menu(kMenuTitles[menu], true, kMenuIcons[menu])) {
      menu_items(menu, builder, ctx);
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
void menu_popup_below(UiContext &ctx, ImVec2 min, ImVec2 max) {
  if (!ImGui::IsPopupOpen(menu_popup_id(), ImGuiPopupFlags_None)) {
    return;
  }
  ImGui::SetNextWindowPos(ImVec2(min.x, max.y));
  if (ImGui::BeginPopupEx(menu_popup_id(),
                          ImGuiWindowFlags_AlwaysAutoResize |
                              ImGuiWindowFlags_NoTitleBar |
                              ImGuiWindowFlags_NoSavedSettings)) {
    render_menu_popup(ctx, about_from_popup());
    ImGui::EndPopup();
  }
}

void handle_menu_shortcuts(UiContext &ctx) {
  const ImGuiIO &io = ImGui::GetIO();
  auto &session = ctx.services.patch_session;
  auto &save_as = ctx.state.save_as_state;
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
        save_as.requested = true;
      }
    }
  }
  const bool save_as_modifier = (io.KeyCtrl || io.KeySuper) && io.KeyShift;
  if (save_as_modifier && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
    save_as.requested = true;
  }
}

} // namespace

bool main_menu_is_native() {
  return megatoy::platform::is_desktop() && native_menu::available();
}

void render_main_menu_button(UiContext &ctx, float size) {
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
  menu_popup_below(ctx, min, max);
}

void render_main_menu_tab_button(UiContext &ctx, ImGuiDockNode *node) {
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
  menu_popup_below(ctx, button->min, button->max);
}

void render_main_menu(UiContext &ctx) {
  auto &state = ctx.state;
  install_native_menu(ctx);
  bool open_about = std::exchange(about_from_popup(), false);
  take_native_requests(ctx, open_about);
  handle_menu_shortcuts(ctx);

  // The folder picker is modal, so it is opened after the menu closes.
  if (state.open_add_folder_dialog) {
    state.open_add_folder_dialog = false;
    app::request_add_workspace_folder(ctx);
  }

  if (open_about) {
    open_about_dialog();
  }
  render_about_dialog(state.open_change_log);
  render_changelog_dialog(state.open_change_log);
}

} // namespace ui
