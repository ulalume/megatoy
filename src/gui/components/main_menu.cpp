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
#include "gui/components/menu_rows.hpp"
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
#include <cmath>
#include <functional>
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ui {

namespace {

/// `keys` with the key the system's shortcuts are held with: "Cmd+Shift+Z".
std::string shortcut(const char *keys) {
  return (ImGui::GetIO().ConfigMacOSXBehaviors ? "Cmd+" : "Ctrl+") +
         std::string(keys);
}

/// Cmd+S, and the row that shows it.
void save(UiContext &ctx) {
  auto &session = ctx.services.patch_session;
  const auto controls =
      patches::save_controls(session, session.active_document());
  if (!controls.save_enabled) {
    return;
  }
  if (controls.saves_in_place) {
    app::save_in_place(session);
  } else {
    ctx.state.save_as_state.requested = true;
  }
}

MenuRows file_rows(UiContext &ctx) {
  auto &session = ctx.services.patch_session;
  const auto controls =
      patches::save_controls(session, session.active_document());
  constexpr bool kWeb = platform::is_web();

  // The browser keeps Ctrl+N and Ctrl+W for windows and tabs of its own.
  MenuRows rows = {
      {"New Patch", [&ctx] { app::new_patch(ctx); }, kWeb ? "" : shortcut("N")},
      menu_separator()};
  const MenuRow save_row{
      controls.save_label,  [&ctx] { save(ctx); }, shortcut("S"), nullptr, "",
      controls.save_enabled};
#if defined(__EMSCRIPTEN__)
  // The two ways out of the editor, as the patch tree names them. The
  // shortcuts offer the same two at the pointer, so neither row shows one.
  if (controls.saves_in_place) {
    rows.push_back(save_row);
  }
  append(rows, save_as_rows(session, ctx.state.save_as_state));
#else
  rows.push_back(save_row);
  if (controls.show_save_as) {
    rows.push_back({"Save As...",
                    [&ctx] { ctx.state.save_as_state.requested = true; },
                    "Shift+" + shortcut("S")});
  }
#endif

  rows.push_back(menu_separator());
  rows.push_back({"Close Patch",
                  [&ctx, document = session.active_document_id()] {
                    app::request_close_document(ctx, document);
                  },
                  kWeb ? "" : shortcut("W")});

  rows.push_back(menu_separator());
  // In the browser a folder is copied in rather than referenced, so it is
  // labelled for what it does.
  rows.push_back({kWeb ? "Import Folder..." : "Add Folder to Workspace...",
                  [&ctx] { ctx.state.open_add_folder_dialog = true; }});
#if defined(__EMSCRIPTEN__)
  rows.push_back(
      {"Import Files...", [&ctx] { app::request_files_import(ctx); }});
#endif
  MenuRow remove{kWeb ? "Delete Folder" : "Remove Folder"};
  remove.submenu = true;
  const auto &preferences = ctx.services.preference_manager;
  for (const auto &folder : preferences.workspace().folders()) {
    if (!preferences.workspace_folder_is_protected(folder.path)) {
      remove.rows.push_back({folder.path.string(), [&ctx, path = folder.path] {
                               app::request_workspace_folder_removal(ctx, path);
                             }});
    }
  }
  remove.enabled = !remove.rows.empty();
  rows.push_back(std::move(remove));
  return rows;
}

MenuRows edit_rows(UiContext &ctx) {
  const auto &history = ctx.services.history();
  // Named for the change it takes back or brings back, when there is one.
  const auto named = [](std::string label, bool enabled,
                        std::string_view change) {
    if (enabled && !change.empty()) {
      label.append(" ").append(change);
    }
    return label;
  };
  MenuRows rows = {{named("Undo", history.can_undo(), history.undo_label()),
                    [&ctx] { app::undo(ctx); }, shortcut("Z"),
                    ICON_MEGATOY_UNDO, "", history.can_undo()},
                   {named("Redo", history.can_redo(), history.redo_label()),
                    [&ctx] { app::redo(ctx); }, shortcut("Shift+Z"),
                    ICON_MEGATOY_REDO, "", history.can_redo()},
                   menu_separator()};
  // These name their target the way the undo entries do, which saves the menu
  // a section heading.
  append(rows,
         operator_rows(ctx, ctx.services.patch_session.active_document()));
  return rows;
}

MenuRows view_rows(UiContext &ctx) {
  auto &prefs = ctx.state.prefs;
  auto &gui = ctx.gui;
  MenuRows rows;
  const auto add = [&rows](const char *icon, const char *title, bool shown,
                           std::function<void()> toggle) {
    rows.push_back({title, std::move(toggle), "", icon, "", true, shown});
  };
  if (!platform::is_web()) {
    add(nullptr, "Fullscreen", gui.is_fullscreen(),
        [&gui] { gui.set_fullscreen(!gui.is_fullscreen()); });
    rows.push_back(menu_separator());
  }
  // The icons stand in a column of their own so the titles line up.
  add(LIBRARY_ICON, LIBRARY_TITLE, prefs.show_patch_selector,
      [&prefs] { prefs.show_patch_selector = !prefs.show_patch_selector; });
  add(PATCH_LAB_ICON, PATCH_LAB_TITLE, prefs.show_patch_lab,
      [&prefs] { toggle_shared_footer_panel(prefs, prefs.show_patch_lab); });
  add(SOFT_KEYBOARD_ICON, SOFT_KEYBOARD_TITLE, prefs.show_midi_keyboard,
      [&prefs] {
        toggle_shared_footer_panel(prefs, prefs.show_midi_keyboard);
      });
  add(WAVEFORM_ICON, WAVEFORM_TITLE, prefs.show_waveform,
      [&prefs] { prefs.show_waveform = !prefs.show_waveform; });
  rows.push_back(menu_separator());
  rows.push_back({"Reset to Default Layout", [&prefs, &gui] {
                    // The views the layout has a place for are shown again, as
                    // at first.
                    const UIPreferences defaults;
                    prefs.show_patch_selector = defaults.show_patch_selector;
                    prefs.show_patch_lab = defaults.show_patch_lab;
                    prefs.show_midi_keyboard = defaults.show_midi_keyboard;
                    prefs.show_waveform = defaults.show_waveform;
                    gui.reset_layout();
                  }});
  return rows;
}

/// The app's own menu, where the system has none.
MenuRows app_rows(UiContext &ctx) {
  auto &state = ctx.state;
  MenuRows rows = {
      {"About megatoy", [&state] { state.open_about = true; }},
      {"Change Log...", [&state] { state.open_change_log = true; }},
      menu_separator(),
      {"Settings...", [&state] { state.open_settings = true; }}};
  if (!platform::is_web()) {
    rows.push_back(menu_separator());
    rows.push_back(
        {"Quit", [&state] { state.exit_requested = true; }, "Alt+F4"});
  }
  return rows;
}

/// What was chosen in the system's menu bar since the last frame.
std::vector<std::function<void()>> &native_choices() {
  static std::vector<std::function<void()>> choices;
  return choices;
}

void install_native_menu(UiContext &ctx) {
  static bool installed = false;
  if (std::exchange(installed, true) || !native_menu::available()) {
    return;
  }
  native_menu::Hooks hooks;
  for (const MainMenu &menu : kMainMenus) {
    hooks.menus.push_back(
        {menu.title, [&ctx, &menu] { return menu.rows(ctx); }});
  }
  auto &state = ctx.state;
  hooks.about = [&state] { state.open_about = true; };
  hooks.change_log = [&state] { state.open_change_log = true; };
  hooks.settings = [&state] { state.open_settings = true; };
  hooks.chosen = [](std::function<void()> action) {
    native_choices().push_back(std::move(action));
  };
  native_menu::install(std::move(hooks));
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
void render_menu_popup(UiContext &ctx) {
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, ui::list_row_spacing());
  if (begin_app_menu()) {
    draw_menu_rows(app_rows(ctx));
    ui::end_menu();
  }
  for (const MainMenu &menu : kMainMenus) {
    if (ui::begin_menu(menu.title, true, menu.icon)) {
      draw_menu_rows(menu.rows(ctx));
      ui::end_menu();
    }
  }
  ImGui::PopStyleVar();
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
    render_menu_popup(ctx);
    ImGui::EndPopup();
  }
}

void handle_menu_shortcuts(UiContext &ctx) {
  const ImGuiIO &io = ImGui::GetIO();
  if (!(io.KeyCtrl || io.KeySuper) || !ImGui::IsKeyPressed(ImGuiKey_S, false) ||
      ImGui::GetTopMostPopupModal() != nullptr) {
    return;
  }
  if (io.KeyShift) {
    ctx.state.save_as_state.requested = true;
  } else {
    save(ctx);
  }
}

} // namespace

const std::array<MainMenu, 3> kMainMenus{
    {{"File", ICON_MEGATOY_FILE, file_rows},
     {"Edit", ICON_MEGATOY_PEN_TO_SQUARE, edit_rows},
     {"View", ICON_MEGATOY_EYE, view_rows}}};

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
  for (const auto &action : std::exchange(native_choices(), {})) {
    action();
  }
  handle_menu_shortcuts(ctx);

  // The folder picker is modal, so it is opened after the menu closes.
  if (std::exchange(state.open_add_folder_dialog, false)) {
    app::request_add_workspace_folder(ctx);
  }

  render_about_dialog(state, ctx.view.about);
  render_changelog_dialog(state.open_change_log);
}

} // namespace ui
