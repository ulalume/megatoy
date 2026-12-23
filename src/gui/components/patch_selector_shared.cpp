#include "patch_selector_shared.hpp"
#include "app/library_actions.hpp"
#include "app/save_actions.hpp"
#include "app/services.hpp"
#include "gui/components/instrument_icon_picker.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/tab_style_button.hpp"

#include "common.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_scale.hpp"
#include "patch_tree_view.hpp"
#include "patches/patch_entry_actions.hpp"
#include "patches/patch_filter.hpp"
#include "patches/save_controls.hpp"
#include "platform/platform_config.hpp"
#include "platform/trash.hpp"
#include "star_rating.hpp"
#include "system/file_manager.hpp"

#include "gui/fonts/megatoy_icons.hpp"
#include <algorithm>
#include <cstring>
#include <imgui.h>
#include <imgui_internal.h>
#include <string>

namespace ui::selector_detail {

namespace {
constexpr const char *kIconPicker = "##icon_picker";
}

bool entry_can_rename(const AppContext &ctx, const patches::PatchEntry &entry) {
  const auto &services = ctx.services;
  return !services.preference_manager.workspace_folder_is_protected(
             entry.full_path) &&
         services.patch_session.repository().can_rename_patch(entry);
}

void entry_context_menu(UiContext &ctx, const patches::PatchEntry &entry,
                        bool allow_remove_folder) {
  if (!ui::begin_popup_context_item()) {
    return;
  }

  auto &session = ctx.services.patch_session;
  auto &library = ctx.view.library;
  const auto actions = patches::entry_menu_actions(
      session, entry, megatoy::platform::is_web(),
      ctx.services.preference_manager.workspace_folder_is_protected(
          entry.full_path),
      allow_remove_folder);

  // Separators sit between groups, so one is drawn only once the group above
  // it has something in it.
  bool anything_drawn = false;
  auto begin_group = [&anything_drawn](bool has_items) {
    if (!has_items) {
      return false;
    }
    if (anything_drawn) {
      ImGui::Separator();
    }
    anything_drawn = true;
    return true;
  };

  if (begin_group(actions.create_patch || actions.create_folder ||
                  actions.save_current || actions.download_folder ||
                  actions.download_patch || actions.save_to_storage ||
                  actions.save_as || actions.duplicate)) {
    if (actions.create_patch && ImGui::MenuItem("New Patch...")) {
      app::request_new_patch(ctx, entry.full_path);
    }
    if (actions.create_folder && ImGui::MenuItem("New Folder...")) {
      // Open now, so the new folder is in view once it exists.
      open_tree_directory(entry.relative_path);
      app::request_new_folder(ctx, entry.full_path);
    }
    if (actions.save_current) {
      ImGui::BeginDisabled(!actions.save_enabled);
      if (ImGui::MenuItem(
              patches::save_controls(session, session.active_document())
                  .save_label)) {
        library.after_tree = [&session] { app::save_in_place(session); };
      }
      ImGui::EndDisabled();
    }
#if defined(MEGATOY_PLATFORM_WEB)
    if (actions.download_folder && ImGui::MenuItem("Download")) {
      app::download_folder(entry);
    }
    if (actions.download_patch) {
      if (const auto extension = download_format_menu(session)) {
        if (actions.is_current) {
          app::download_current_patch(session, *extension);
        } else {
          app::download_patch_entry(ctx, entry, *extension);
        }
      }
    }
    if (actions.save_to_storage &&
        ImGui::MenuItem("Save to Browser Storage...")) {
      app::ask_save_to_storage(session, ctx.state.save_as_state);
    }
#endif
    if (actions.save_as && ImGui::MenuItem("Save As...")) {
      ctx.state.save_as_state.requested = true;
    }
    if (actions.duplicate && ImGui::MenuItem("Duplicate...")) {
      library.after_tree = [&ctx, path = entry.relative_path] {
        const auto *source = ctx.services.patch_session.find_entry(path);
        if (source != nullptr) {
          // Copied: the write rebuilds the tree, and the entry with it.
          app::request_patch_duplicate(ctx, patches::PatchEntry(*source));
        }
      };
    }
  }

  if (begin_group(actions.rate)) {
    if (ImGui::MenuItem("Icon...")) {
      library.after_tree = [&library, path = entry.relative_path] {
        library.icon_picker_entry = path;
        ImGui::OpenPopup(kIconPicker);
      };
    }
    if (ui::begin_menu("Rating")) {
      const int rating = entry.metadata ? entry.metadata->star_rating : 0;
      for (int stars = 0; stars <= 5; ++stars) {
        const char *label = stars == 0 ? "None" : kStarLabels[stars].data();
        if (ImGui::MenuItem(label, nullptr, stars == rating)) {
          library.after_tree = [&session, path = entry.relative_path, stars] {
            if (const auto *rated = session.find_entry(path)) {
              session.set_entry_rating(*rated, stars);
            }
          };
        }
      }
      ui::end_menu();
    }
  }

  if (begin_group(actions.reveal)) {
    if (ImGui::MenuItem(megatoy::system::reveal_in_file_manager_label())) {
      // An instrument inside a bank shows the bank, the file it is in.
      megatoy::system::reveal_in_file_manager(entry.full_path);
    }
  }

  if (begin_group(actions.rename || actions.delete_patch)) {
    if (actions.rename && ImGui::MenuItem("Rename...")) {
      app::request_patch_rename(ctx, entry);
    }
    const std::string delete_label =
        platform::trash::available()
            ? std::string("Move to ") + platform::trash::name() + "..."
        : entry.is_directory && entry.format.empty() ? "Delete Folder..."
                                                     : "Delete...";
    if (actions.delete_patch && ImGui::MenuItem(delete_label.c_str())) {
      app::request_patch_deletion(ctx, entry);
    }
  }

  if (begin_group(actions.remove_folder)) {
    const char *label =
        megatoy::platform::is_web() ? "Delete Folder..." : "Remove Folder";
    if (ImGui::MenuItem(label)) {
      library.after_tree = [&ctx, folder = entry.full_path] {
        app::request_workspace_folder_removal(ctx, folder);
      };
    }
  }

  ui::end_popup();
}

void render_icon_picker(UiContext &ctx) {
  if (!ImGui::BeginPopup(kIconPicker)) {
    return;
  }
  auto &session = ctx.services.patch_session;
  if (const auto *entry =
          session.find_entry(ctx.view.library.icon_picker_entry)) {
    const std::string icon(patches::icon_of(entry));
    if (const auto picked = instrument_icon_list(icon)) {
      session.set_entry_icon(*entry, *picked);
      ImGui::CloseCurrentPopup();
    }
  } else {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

namespace {

/// The search box's text, whether its row shows, and whether the box takes
/// the keyboard in the next frame.
struct SearchRow {
  std::string text;
  bool open = false;
  bool focus = false;
};

SearchRow &search_row() {
  static SearchRow row;
  return row;
}

bool is_filtering() {
  const auto search = library_search();
  return !search.text_lower.empty() || search.stars.active();
}

} // namespace

patches::SearchQuery library_search() {
  return patches::parse_search(search_row().text);
}

void render_search_button() {
  auto &row = search_row();
  const bool filtering = is_filtering();
  const bool pressed = tab_style_button(
      "##search_button", ICON_MEGATOY_MAGNIFYING_GLASS, row.open, filtering,
      row.open || filtering ? ImGui::GetColorU32(ImGuiCol_Text)
                            : styles::color_u32(styles::MegatoyCol::TextMuted));
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Search");
  }
  if (pressed) {
    row.open = !row.open;
    row.focus = row.open;
  }
  // Not while another box takes the keys or a dialog is up.
  const ImGuiIO &io = ImGui::GetIO();
  if (!io.WantTextInput && ImGui::GetTopMostPopupModal() == nullptr &&
      (io.KeyCtrl || io.KeySuper) && !io.KeyShift && !io.KeyAlt &&
      ImGui::IsKeyPressed(ImGuiKey_F, false)) {
    row.open = true;
    row.focus = true;
  }
}

bool search_row_open() {
  auto &row = search_row();
  row.open = row.open || is_filtering();
  return row.open;
}

void render_search_row() {
  auto &row = search_row();
  char search_buffer[128];
  std::strncpy(search_buffer, row.text.c_str(), sizeof(search_buffer));
  search_buffer[sizeof(search_buffer) - 1] = '\0';

  // Into the box as the row opens; back into it once a rating is picked,
  // typing on after its text rather than over it.
  static bool to_end = false;
  if (row.focus) {
    ImGui::SetKeyboardFocusHere();
    row.focus = false;
    to_end = true;
  }
  const auto place_cursor = [](ImGuiInputTextCallbackData *data) {
    if (to_end) {
      data->ClearSelection();
      data->CursorPos = data->BufTextLen;
      to_end = false;
    }
    return 0;
  };
  const ImGuiStyle &style = ImGui::GetStyle();
  const float stars_width = star_rating_width();
  // The box takes the row up to the stars at its right end.
  ImGui::SetNextItemWidth(ImGui::GetCurrentWindow()->WorkRect.Max.x -
                          ImGui::GetCursorScreenPos().x - stars_width -
                          style.ItemSpacing.x);
  // The clear button sits over the box's right end and has to win the hover.
  ImGui::SetNextItemAllowOverlap();
  if (ImGui::InputTextWithHint(
          "##SharedSearch", ICON_MEGATOY_MAGNIFYING_GLASS " Search...",
          search_buffer, sizeof(search_buffer),
          ImGuiInputTextFlags_CallbackAlways, place_cursor)) {
    row.text = search_buffer;
  }
  const bool typing = ImGui::IsItemActive();
  const bool box_left = ImGui::IsItemDeactivated();
  // The box shows it takes the keys by its text cursor alone, without the
  // keyboard navigation's frame.
  if (typing) {
    ImGui::SetNavCursorVisible(false);
  }
  const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
  // Escape leaves the box, and clears the search and shuts the row.
  if (box_left && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    row.text.clear();
    row.open = false;
  }
  if (!row.text.empty()) {
    const float size = box.GetHeight();
    ImGui::SetCursorScreenPos(ImVec2(box.Max.x - size, box.Min.y));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text,
                          ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    if (ImGui::Button(ICON_MEGATOY_XMARK "##clear_search",
                      ImVec2(size, size))) {
      row.text.clear();
      row.focus = true;
    }
    ImGui::PopStyleColor(2);
  }

  // The stars, dragged as the editor's rating is to show the patches rated
  // that many or more.
  ImGui::SetCursorScreenPos(ImVec2(box.Max.x + style.ItemSpacing.x, box.Min.y));
  int stars = patches::least_stars(library_search().stars);
  if (star_rating_slider("##stars", stars, "Rating")) {
    row.text = patches::with_least_stars(row.text, stars);
  }
  const bool rating = ImGui::IsItemActive();
  if (ImGui::IsItemDeactivated()) {
    row.focus = true;
  }

  // Left with nothing in it, the row shuts.
  if (box_left && !rating && !row.focus && !is_filtering()) {
    row.open = false;
  }
}

} // namespace ui::selector_detail
