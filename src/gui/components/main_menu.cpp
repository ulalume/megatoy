#include "main_menu.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/named_slider.hpp"

#include "patches/save_controls.hpp"
#include "platform/platform_config.hpp"
#include <algorithm>
#include <array>
#include <filesystem>
#include <optional>

#include "about_dialog.hpp"
#include "changelog_dialog.hpp"
#include "gui/components/common.hpp"
#include "gui/components/footer_bar.hpp"
#include "gui/components/panel.hpp"
#include "gui/components/preferences.hpp"
#include "gui/file_prompts.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/image/app_icon.hpp"
#include "gui/save_export_actions.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "ym2612/chip.hpp"
#include "ym2612/operator_edit.hpp"
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>
#include <iterator>
#include <string>
#include <string_view>

namespace ui {

namespace {

/// A menu in the bar, highlighted from the bar's top to its bottom.
bool begin_bar_menu(const char *label) {
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, ui::bar_item_spacing());
  const bool open = ImGui::BeginMenu(label);
  ImGui::PopStyleVar();
  if (open) {
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, ui::list_row_spacing());
  }
  return open;
}

/// The text logo beside the app's icon, a bar item's height.
constexpr float kBarLogoHeight = 14.0f;

const Picture &bar_logo() {
  static const Picture logo = load_picture("images/text_logo_small.png");
  return logo;
}

/// The app menu's icon, and the text logo beside it with `logo`.
struct AppMenuLook {
  float icon = 0.0f;
  float gap = 0.0f;
  ImVec2 logo;
  float width() const { return icon + gap + logo.x; }
};

AppMenuLook app_menu_look(bool logo) {
  AppMenuLook look;
  look.icon = ImGui::GetTextLineHeight() + ui::scale::px(10.0f);
  const Picture &picture = bar_logo();
  if (logo && picture.texture != ImTextureID{} && picture.size.y > 0.0f) {
    const float height = ui::scale::px(kBarLogoHeight);
    look.logo = ImVec2(height * picture.size.x / picture.size.y, height);
    look.gap = ImGui::GetStyle().ItemInnerSpacing.x;
  }
  return look;
}

/// The app menu's label: spaces as wide as its icon and logo, which are
/// drawn over them.
std::string app_menu_label(bool logo) {
  if (app_icon() == ImTextureID{}) {
    return "megatoy";
  }
  const float space = ImGui::CalcTextSize(" ").x;
  return std::string(static_cast<std::size_t>(
                         std::ceil(app_menu_look(logo).width() / space)),
                     ' ') +
         "##megatoy";
}

/**
 * The menu holding About and Quit, shown as the app's icon. The label is
 * blank space as wide as the icon, which is drawn over it afterwards so the
 * menu's hover highlight stays underneath.
 */
bool begin_app_menu(bool logo) {
  const ImTextureID icon = app_icon();
  const std::string label = app_menu_label(logo);
  if (icon == ImTextureID{}) {
    return begin_bar_menu(label.c_str());
  }
  const AppMenuLook look = app_menu_look(logo);
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  const ImVec2 start = ImGui::GetCursorScreenPos();
  const float label_width = ImGui::CalcTextSize(label.c_str(), nullptr, true).x;
  const bool open = begin_bar_menu(label.c_str());
  // A menu bar item's label starts half an item spacing in.
  const float x = start.x + ImGui::GetStyle().ItemSpacing.x * 0.5f +
                  (label_width - look.width()) * 0.5f;
  const float middle = start.y + ImGui::GetFrameHeight() * 0.5f;
  draw_list->AddImage(icon, ImVec2(x, middle - look.icon * 0.5f),
                      ImVec2(x + look.icon, middle + look.icon * 0.5f));
  if (look.logo.x > 0.0f) {
    const float logo_x = x + look.icon + look.gap;
    draw_list->AddImage(
        bar_logo().texture, ImVec2(logo_x, middle - look.logo.y * 0.5f),
        ImVec2(logo_x + look.logo.x, middle + look.logo.y * 0.5f));
  }
  return open;
}

/// A View menu switch for a panel, its icon in a column of its own so the
/// titles line up.
void panel_menu_item(const char *icon, const char *title, bool &shown) {
  if (ImGui::MenuItemEx(title, icon, nullptr, shown)) {
    shown = !shown;
  }
}

/// A menu of the bar, named with its icon, or shown as the icon alone.
struct BarMenu {
  const char *full;
  const char *icon;
  const char *label(BarCentreFit fit) const {
    return fit == BarCentreFit::Icon ? icon : full;
  }
};
constexpr BarMenu kFileMenu{ICON_MEGATOY_FILE " File###File",
                            ICON_MEGATOY_FILE "###File"};
constexpr BarMenu kEditMenu{ICON_MEGATOY_PEN_TO_SQUARE " Edit###Edit",
                            ICON_MEGATOY_PEN_TO_SQUARE "###Edit"};
constexpr BarMenu kViewMenu{ICON_MEGATOY_EYE " View###View",
                            ICON_MEGATOY_EYE "###View"};

/// How far a menu in the bar takes the next one along.
float bar_menu_advance(const char *label) {
  return ImGui::CalcTextSize(label, nullptr, true).x +
         ImGui::GetStyle().ItemSpacing.x * 2.0f;
}


/// How much of the bar fits: the menus named in full or as icons alone,
/// and whether the app menu has its text logo.
struct BarFit {
  BarCentreFit menus = BarCentreFit::Full;
  /// Whether the text logo stands beside the app's icon.
  bool logo = false;
};

/// As the bar narrows, the logo goes first, then the menus keep only their
/// icons. Measured from after the app menu.
BarFit fit_bar() {
  const float width = ImGui::GetWindowWidth();
  const float menus_start = ImGui::GetCursorPosX();
  const auto menus_end = [&](BarCentreFit fit, bool logo) {
    return menus_start + bar_menu_advance(app_menu_label(logo).c_str()) +
           bar_menu_advance(kFileMenu.label(fit)) +
           bar_menu_advance(kEditMenu.label(fit)) +
           bar_menu_advance(kViewMenu.label(fit));
  };
  if (menus_end(BarCentreFit::Full, true) <= width) {
    return {BarCentreFit::Full, true};
  }
  if (menus_end(BarCentreFit::Full, false) <= width) {
    return {BarCentreFit::Full, false};
  }
  return {BarCentreFit::Icon, false};
}

void file_menu_items(MainMenuContext &context,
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
  if (ImGui::MenuItem("New Patch", new_shortcut) && context.new_patch) {
    context.new_patch();
  }
  ImGui::Separator();

  const char *save_shortcut = mac_behavior ? "Cmd+S" : "Ctrl+S";
#if defined(MEGATOY_PLATFORM_WEB)
  // The two ways out of the editor, as the patch tree names them. The
  // shortcuts offer the same two at the pointer, so neither row shows one.
  if (is_user_patch) {
    ImGui::BeginDisabled(save_disabled);
    if (ImGui::MenuItem(controls.save_label, save_shortcut)) {
      trigger_save(session, context.save_state);
    }
    ImGui::EndDisabled();
  }
  if (const auto extension = download_format_menu(session)) {
    download_current_patch(session, *extension);
  }
  if (ImGui::MenuItem("Save to Browser Storage...")) {
    request_save_to_storage(context.save_state);
  }
#else
  const char *save_label = controls.save_label;
  if (save_disabled)
    ImGui::BeginDisabled(true);
  if (ImGui::MenuItem(save_label, save_shortcut)) {
    if (is_user_patch) {
      trigger_save(session, context.save_state);
    } else {
      request_save_as(context.save_state);
    }
  }
  if (save_disabled)
    ImGui::EndDisabled();

  const char *save_as_shortcut = mac_behavior ? "Shift+Cmd+S" : "Shift+Ctrl+S";
  if (controls.show_save_as &&
      ImGui::MenuItem("Save As...", save_as_shortcut)) {
    request_save_as(context.save_state);
  }
#endif

  ImGui::Separator();
  // The browser keeps Ctrl+W for closing its own tab.
  const char *close_shortcut = megatoy::platform::is_web()
                                   ? nullptr
                                   : (mac_behavior ? "Cmd+W" : "Ctrl+W");
  if (ImGui::MenuItem("Close Patch", close_shortcut) && context.close_patch) {
    context.close_patch();
  }

  {
    ImGui::Separator();
    // In the browser a folder is copied in rather than referenced, so it
    // is labelled for what it does.
    const char *label = PreferenceManager::folder_add_is_import()
                            ? "Import Folder..."
                            : "Add Folder to Workspace...";
    if (ImGui::MenuItem(label)) {
      context.open_add_folder_dialog = true;
    }

    const auto &folders = context.preferences.workspace().folders();
    const bool has_removable_folder =
        std::any_of(folders.begin(), folders.end(), [&](const auto &folder) {
          return !context.preferences.workspace_folder_is_protected(
              folder.path);
        });
    const char *remove_label =
        megatoy::platform::is_web() ? "Delete Folder" : "Remove Folder";
    if (ui::begin_menu(remove_label, has_removable_folder)) {
      std::optional<std::filesystem::path> to_remove;
      for (const auto &folder : folders) {
        if (context.preferences.workspace_folder_is_protected(folder.path)) {
          continue;
        }
        if (ImGui::MenuItem(folder.path.string().c_str())) {
          to_remove = folder.path;
        }
      }
      ui::end_menu();
      if (to_remove && context.remove_workspace_folder) {
        context.remove_workspace_folder(*to_remove);
      }
    }
  }
}

void edit_menu_items(MainMenuContext &context) {
  auto &session = context.patch_session;
  auto &history = context.history();
  const ImGuiIO &io = ImGui::GetIO();
  const bool mac_behavior = io.ConfigMacOSXBehaviors;
  const char *undo_shortcut = mac_behavior ? "Cmd+Z" : "Ctrl+Z";
  const char *redo_shortcut = mac_behavior ? "Cmd+Shift+Z" : "Ctrl+Shift+Z";

  // Named for the change it takes back or brings back, when there is one.
  const auto history_item = [](std::string label, std::string_view change,
                               const char *shortcut, bool enabled,
                               const std::function<void()> &act) {
    if (enabled && !change.empty()) {
      label.append(" ");
      label.append(change);
    }
    if (ImGui::MenuItem(label.c_str(), shortcut, false, enabled) && act) {
      act();
    }
  };
  history_item(ICON_MEGATOY_UNDO " Undo", history.undo_label(), undo_shortcut,
               history.can_undo(), context.undo);
  history_item(ICON_MEGATOY_REDO " Redo", history.redo_label(), redo_shortcut,
               history.can_redo(), context.redo);

  ImGui::Separator();

  // The items name their target the way the undo entries above do, which
  // saves the menu a section heading.
  OperatorCommandContext operator_commands{
      session.current_patch().instrument, context.operator_edit(),
      context.operator_clipboard, context.begin_patch_history,
      context.commit_patch_history};
  render_operator_command_items(operator_commands);
}

void view_menu_items(MainMenuContext &context) {
  auto &ui_prefs = context.ui_prefs;

  if (context.gui.supports_fullscreen()) {
    bool fullscreen = context.gui.is_fullscreen();
    if (ImGui::MenuItem("Fullscreen", nullptr, fullscreen)) {
      context.gui.set_fullscreen(!fullscreen);
    }
    ImGui::Separator();
  }

  panel_menu_item(LIBRARY_ICON, LIBRARY_TITLE, ui_prefs.show_patch_selector);
  if (ImGui::MenuItemEx(PATCH_LAB_TITLE, PATCH_LAB_ICON, nullptr,
                        ui_prefs.show_patch_lab)) {
    toggle_shared_footer_panel(ui_prefs, ui_prefs.show_patch_lab);
  }
  if (ImGui::MenuItemEx(SOFT_KEYBOARD_TITLE, SOFT_KEYBOARD_ICON, nullptr,
                        ui_prefs.show_midi_keyboard)) {
    toggle_shared_footer_panel(ui_prefs, ui_prefs.show_midi_keyboard);
  }
  panel_menu_item(WAVEFORM_ICON, WAVEFORM_TITLE, ui_prefs.show_waveform);
  panel_menu_item(PREFERENCES_ICON, PREFERENCES_TITLE,
                  ui_prefs.show_preferences);

  ImGui::Separator();

  if (ImGui::MenuItem("Reset to Default Layout")) {
    // The views the layout has a place for are shown again, as at first.
    const UIPreferences defaults;
    ui_prefs.show_patch_selector = defaults.show_patch_selector;
    ui_prefs.show_patch_lab = defaults.show_patch_lab;
    ui_prefs.show_midi_keyboard = defaults.show_midi_keyboard;
    ui_prefs.show_waveform = defaults.show_waveform;
    context.gui.reset_layout();
  }
}

} // namespace
void render_main_menu(MainMenuContext &context) {
  bool open_about = false;
  const ImGuiIO &io = ImGui::GetIO();
  // A taller bar than the frame padding alone would give. It stays pushed
  // until the bar ends so the items centre in it and the menus open below it.
  const ImVec2 padding = ImGui::GetStyle().FramePadding;
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                      ImVec2(padding.x, padding.y + ui::scale::px(6.0f)));
  if (ImGui::BeginMainMenuBar()) {
    auto &session = context.patch_session;
    const auto controls =
        patches::save_controls(session, session.active_document());
    const bool is_user_patch = controls.saves_in_place;
    const bool save_disabled = !controls.save_enabled;
    const BarFit fit = fit_bar();
    if (begin_app_menu(fit.logo)) {
      const bool mac_behavior = io.ConfigMacOSXBehaviors;

      if (ImGui::MenuItem("About megatoy")) {
        open_about = true;
      }
      if (ImGui::MenuItem("Change Log...")) {
        open_changelog_dialog();
      }
      if (context.gui.supports_quit()) {
        ImGui::Separator();
        if (ImGui::MenuItem("Quit", mac_behavior ? "Cmd+Q" : "Alt+F4")) {
          context.gui.set_should_close(true);
        }
      }
      ui::end_menu();
    }
    if (begin_bar_menu(kFileMenu.label(fit.menus))) {
      file_menu_items(context, controls);
      ui::end_menu();
    }
    if (begin_bar_menu(kEditMenu.label(fit.menus))) {
      edit_menu_items(context);
      ui::end_menu();
    }
    if (begin_bar_menu(kViewMenu.label(fit.menus))) {
      view_menu_items(context);
      ui::end_menu();
    }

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

    // Not gated on supports_quit(): saving has nothing to do with whether
    // the platform can be quit, and on the web that gate never opens.
    if (!save_disabled) {
      const bool primary_modifier = (io.KeyCtrl || io.KeySuper) && !io.KeyShift;
      if (primary_modifier && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        if (is_user_patch) {
          trigger_save(session, context.save_state);
        } else {
          request_save_as(context.save_state);
        }
      }
    }
    const bool save_as_modifier = (io.KeyCtrl || io.KeySuper) && io.KeyShift;
    if (save_as_modifier && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
      request_save_as(context.save_state);
    }

    ImGui::EndMainMenuBar();
  }
  ImGui::PopStyleVar();

  if (open_about) {
    open_about_dialog();
  }
  render_about_dialog();
  render_changelog_dialog();
}

} // namespace ui
