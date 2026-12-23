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

namespace {

/// What an entry's menu offers, in groups with a line between them.
MenuRows entry_rows(UiContext &ctx, const patches::PatchEntry &entry,
                    bool allow_remove_folder) {
  auto &session = ctx.services.patch_session;
  const auto actions = patches::entry_menu_actions(
      session, entry, megatoy::platform::is_web(),
      ctx.services.preference_manager.workspace_folder_is_protected(
          entry.full_path),
      allow_remove_folder);

  MenuRows rows;
  const auto offer = [&rows](bool offered, std::string label,
                             std::function<void()> action) {
    if (offered) {
      rows.push_back({std::move(label), std::move(action)});
    }
  };
  const auto next_group = [&rows] {
    if (!rows.empty() && !rows.back().separator) {
      rows.push_back(menu_separator());
    }
  };
  // By path: a change to the folder rebuilds the tree the entry is in.
  const auto with_entry = [&ctx, path = entry.relative_path](auto act) {
    return [&ctx, path, act] {
      if (const auto listed = listed_entry(ctx, path)) {
        act(ctx, *listed);
      }
    };
  };

  offer(actions.create_patch, "New Patch...", [&ctx, folder = entry.full_path] {
    app::request_new_patch(ctx, folder);
  });
  offer(actions.create_folder, "New Folder...",
        with_entry([](UiContext &ui, const patches::PatchEntry &folder) {
          // Open now, so the new folder is in view once it exists.
          open_tree_directory(folder.relative_path);
          app::request_new_folder(ui, folder.full_path);
        }));
  if (actions.save_current) {
    offer(true,
          patches::save_controls(session, session.active_document()).save_label,
          [&session] { app::save_in_place(session); });
    rows.back().enabled = actions.save_enabled;
  }
#if defined(MEGATOY_PLATFORM_WEB)
  offer(actions.download_folder, "Download",
        [folder = entry.full_path] { app::download_folder(folder); });
  if (actions.save_to_storage) {
    append(rows, save_as_rows(session, ctx.state.save_as_state));
  } else if (actions.download_patch) {
    rows.push_back(download_row(
        session, [&ctx, path = entry.relative_path](const std::string &format) {
          if (const auto listed = listed_entry(ctx, path)) {
            app::download_patch_entry(ctx, *listed, format);
          }
        }));
  }
#endif
  offer(actions.save_as, "Save As...",
        [&ctx] { ctx.state.save_as_state.requested = true; });
  offer(actions.duplicate, "Duplicate...",
        with_entry(app::request_patch_duplicate));

  next_group();
  if (actions.rate) {
    offer(true, "Icon...", [&ctx, path = entry.relative_path] {
      ctx.view.library.icon_picker_entry = path;
      ImGui::OpenPopup(kIconPicker);
    });
    MenuRow rating{"Rating"};
    rating.submenu = true;
    const int rated = entry.metadata ? entry.metadata->star_rating : 0;
    for (int stars = 0; stars <= 5; ++stars) {
      MenuRow row{
          stars == 0 ? "None" : std::string(kStarLabels[stars]),
          with_entry([stars](UiContext &ui, const patches::PatchEntry &listed) {
            ui.services.patch_session.set_entry_rating(listed, stars);
          })};
      row.checked = stars == rated;
      rating.rows.push_back(std::move(row));
    }
    rows.push_back(std::move(rating));
  }

  next_group();
  // An instrument inside a bank shows the bank, the file it is in.
  offer(actions.reveal, megatoy::system::reveal_in_file_manager_label(),
        [path = entry.full_path] {
          megatoy::system::reveal_in_file_manager(path);
        });

  next_group();
  offer(actions.rename, "Rename...", with_entry(app::request_patch_rename));
  offer(actions.delete_patch,
        platform::trash::available()
            ? std::string("Move to ") + platform::trash::name() + "..."
        : entry.is_directory && entry.format.empty() ? "Delete Folder..."
                                                     : "Delete...",
        with_entry(app::request_patch_deletion));

  next_group();
  offer(actions.remove_folder,
        megatoy::platform::is_web() ? "Delete Folder..." : "Remove Folder",
        [&ctx, folder = entry.full_path] {
          app::request_workspace_folder_removal(ctx, folder);
        });
  if (!rows.empty() && rows.back().separator) {
    rows.pop_back();
  }
  return rows;
}

} // namespace

void entry_context_menu(UiContext &ctx, const patches::PatchEntry &entry,
                        bool allow_remove_folder) {
  if (ui::begin_popup_context_item()) {
    draw_menu_rows(entry_rows(ctx, entry, allow_remove_folder),
                   ctx.view.library.after_tree);
    ui::end_popup();
  }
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
