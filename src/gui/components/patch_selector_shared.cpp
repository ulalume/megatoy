#include "patch_selector_shared.hpp"
#include "gui/components/centred_glyph.hpp"
#include "gui/components/instrument_icon_picker.hpp"
#include "gui/components/menu_rows.hpp"

#include "common.hpp"
#include "file_manager.hpp"
#include "gui/save_export_actions.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "patch_tree_view.hpp"
#include "patches/patch_entry_actions.hpp"
#include "patches/patch_filter.hpp"
#include "platform/platform_config.hpp"
#include "platform/trash.hpp"
#include "star_rating.hpp"

#include "gui/fonts/megatoy_icons.hpp"
#include <algorithm>
#include <cstring>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>

namespace ui::selector_detail {

bool entry_can_rename(const PatchSelectorContext &context,
                      const patches::PatchEntry &entry) {
  const bool protected_folder = context.folder_is_protected &&
                                context.folder_is_protected(entry.full_path);
  return patches::entry_can_rename(context.repository, entry,
                                   static_cast<bool>(context.rename_patch),
                                   protected_folder);
}

bool entry_can_delete(const PatchSelectorContext &context,
                      const patches::PatchEntry &entry) {
  return patches::entry_can_delete(context.repository, entry,
                                   static_cast<bool>(context.delete_patch));
}

void entry_context_menu(PatchSelectorContext &context,
                        const patches::PatchEntry &entry,
                        bool allow_remove_folder) {
  if (!ui::begin_popup_context_item()) {
    return;
  }

  const patches::EntryMenuCapabilities available{
      .create_patch = static_cast<bool>(context.create_patch_in),
      .create_folder = static_cast<bool>(context.create_folder_in),
      .save_current = static_cast<bool>(context.save_current_patch),
      .download_folder = static_cast<bool>(context.download_entry),
      .download_current = static_cast<bool>(context.download_current_patch),
      .download_patch = static_cast<bool>(context.download_patch_entry),
      .save_to_storage =
          static_cast<bool>(context.save_current_patch_to_storage),
      .save_as = static_cast<bool>(context.save_current_patch_as),
      .duplicate = static_cast<bool>(context.duplicate_patch),
      .rename = static_cast<bool>(context.rename_patch),
      .delete_patch = static_cast<bool>(context.delete_patch),
      .remove_folder = static_cast<bool>(context.remove_folder),
      .reveal = static_cast<bool>(context.reveal_in_file_manager)};
  const bool protected_folder = context.folder_is_protected &&
                                context.folder_is_protected(entry.full_path);
  const auto actions = patches::entry_menu_actions(
      context.session, entry, available, protected_folder, allow_remove_folder);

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
                  actions.download_patch ||
                  (actions.save_to_storage || actions.save_as) ||
                  actions.duplicate)) {
    if (actions.create_patch && ImGui::MenuItem("New Patch...")) {
      context.create_patch_in(entry.full_path);
    }
    if (actions.create_folder && ImGui::MenuItem("New Folder...")) {
      // Open now, so the new folder is in view once it exists.
      open_tree_directory(entry.relative_path);
      context.create_folder_in(entry.full_path);
    }
    if (actions.save_current) {
      ImGui::BeginDisabled(!actions.save_enabled);
      if (ImGui::MenuItem(context.session.save_label_for(true))) {
        context.pending_menu_action = PendingMenuAction::SaveCurrent;
      }
      ImGui::EndDisabled();
    }
    if (actions.download_folder && ImGui::MenuItem("Download")) {
      context.download_entry(entry);
    }
    std::optional<std::string> download_extension;
    if (actions.download_patch) {
      download_extension = ui::download_format_menu(context.session);
    }
    if (actions.save_to_storage || actions.save_as) {
      if (actions.save_to_storage) {
        if (ImGui::MenuItem("Save to Browser Storage...")) {
          context.save_current_patch_to_storage();
        }
      } else if (ImGui::MenuItem("Save As...")) {
        context.save_current_patch_as();
      }
    }
    // Written once the tree is drawn, as a rating is.
    if (actions.duplicate && ImGui::MenuItem("Duplicate...")) {
      context.pending_duplicate = entry.relative_path;
    }
    if (download_extension) {
      if (actions.is_current) {
        context.download_current_patch(*download_extension);
      } else {
        context.download_patch_entry(entry, *download_extension);
      }
    }
  }

  // Written once the tree is drawn: the write rebuilds it, and `entry`
  // with it.
  if (begin_group(actions.rate)) {
    if (ImGui::MenuItem("Icon...")) {
      context.pending_icon_picker = entry.relative_path;
    }
    if (ui::begin_menu("Rating")) {
      const int rating = entry.metadata ? entry.metadata->star_rating : 0;
      for (int stars = 0; stars <= 5; ++stars) {
        const char *label = stars == 0 ? "None" : kStarLabels[stars].data();
        if (ImGui::MenuItem(label, nullptr, stars == rating)) {
          context.pending_rating = PendingRating{entry.relative_path, stars};
        }
      }
      ui::end_menu();
    }
  }

  // Whether a file manager exists is the composition root's call -- the
  // callback is simply absent on platforms without one.
  if (begin_group(actions.reveal)) {
    if (ImGui::MenuItem(ui::reveal_in_file_manager_label())) {
      // An instrument inside a bank shows the bank, the file it is in.
      context.reveal_in_file_manager(entry.full_path);
    }
  }

  if (begin_group(actions.rename || actions.delete_patch)) {
    if (actions.rename && ImGui::MenuItem("Rename...")) {
      context.rename_patch(entry);
    }
    const std::string delete_label =
        platform::trash::available()
            ? std::string("Move to ") + platform::trash::name() + "..."
        : entry.is_directory && entry.format.empty() ? "Delete Folder..."
                                                     : "Delete...";
    if (actions.delete_patch && ImGui::MenuItem(delete_label.c_str())) {
      context.delete_patch(entry);
    }
  }

  if (begin_group(actions.remove_folder)) {
    const char *label =
        megatoy::platform::is_web() ? "Delete Folder..." : "Remove Folder";
    if (ImGui::MenuItem(label)) {
      context.pending_remove_folder = entry.full_path;
    }
  }

  ui::end_popup();
}

void render_icon_picker(PatchSelectorContext &context) {
  static std::string picking;
  if (context.pending_icon_picker) {
    picking = std::move(*context.pending_icon_picker);
    context.pending_icon_picker.reset();
    ImGui::OpenPopup("##icon_picker");
  }
  if (!ImGui::BeginPopup("##icon_picker")) {
    return;
  }
  if (const auto *entry = context.session.find_entry(picking)) {
    const std::string icon(patches::icon_of(entry));
    if (auto picked = instrument_icon_list(icon)) {
      context.pending_icon = PendingIcon{picking, std::move(*picked)};
      ImGui::CloseCurrentPopup();
    }
  } else {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

namespace {

/// Whether the search row shows, and whether its box takes the keyboard in
/// the next frame.
struct SearchRow {
  bool open = false;
  bool focus = false;
};

SearchRow &search_row() {
  static SearchRow row;
  return row;
}

bool is_filtering(const PatchSelectorContext &context) {
  const auto search = patches::parse_search(context.prefs.metadata_search_query);
  return !search.text_lower.empty() || search.stars.active();
}

} // namespace

bool header_button(const char *id, const char *icon, bool shown, bool held,
                   ImU32 icon_color) {
  const float size = ImGui::GetFrameHeight();
  const ImVec2 extent(size, size);
  bool pressed = false;
  if (held) {
    ImGui::Dummy(extent);
  } else {
    // Taken as it goes down, as a tab is: a search box left as the button
    // is pressed shuts its row before the button is let go.
    pressed =
        ImGui::InvisibleButton(id, extent, ImGuiButtonFlags_PressedOnClick);
  }
  const ImU32 fill =
      ImGui::GetColorU32(held                     ? ImGuiCol_HeaderActive
                         : shown                  ? ImGuiCol_TabSelected
                         : ImGui::IsItemHovered() ? ImGuiCol_TabHovered
                                                  : ImGuiCol_Tab);
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  ImGui::GetWindowDrawList()->AddRectFilled(min, max, fill,
                                            ImGui::GetStyle().TabRounding);
  draw_centred_glyph(icon, min, max, icon_color);
  return pressed;
}

void render_search_button(PatchSelectorContext &context) {
  auto &row = search_row();
  const bool filtering = is_filtering(context);
  const bool pressed = header_button(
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
  const ImGuiIO &io = ImGui::GetIO();
  if ((io.KeyCtrl || io.KeySuper) && !io.KeyShift && !io.KeyAlt &&
      ImGui::IsKeyPressed(ImGuiKey_F, false)) {
    row.open = true;
    row.focus = true;
  }
}

bool search_row_open(const PatchSelectorContext &context) {
  auto &row = search_row();
  row.open = row.open || is_filtering(context);
  return row.open;
}

void render_search_row(PatchSelectorContext &context) {
  auto &row = search_row();
  auto &prefs = context.prefs;
  char search_buffer[128];
  std::strncpy(search_buffer, prefs.metadata_search_query.c_str(),
               sizeof(search_buffer));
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
          "##SharedSearch", "Search...", search_buffer, sizeof(search_buffer),
          ImGuiInputTextFlags_CallbackAlways, place_cursor)) {
    prefs.metadata_search_query = std::string(search_buffer);
  }
  const bool typing = ImGui::IsItemActive();
  const bool box_left = ImGui::IsItemDeactivated();
  // The box shows it takes the keys by its text cursor alone, without the
  // keyboard navigation's frame.
  if (typing) {
    ImGui::SetNavCursorVisible(false);
  }
  const ImRect box(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
  if (typing && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    prefs.metadata_search_query.clear();
    row.open = false;
  }
  if (!prefs.metadata_search_query.empty()) {
    const float size = box.GetHeight();
    ImGui::SetCursorScreenPos(ImVec2(box.Max.x - size, box.Min.y));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Text,
                          ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    if (ImGui::Button(ICON_MEGATOY_XMARK "##clear_search",
                      ImVec2(size, size))) {
      prefs.metadata_search_query.clear();
      row.focus = true;
    }
    ImGui::PopStyleColor(2);
  }

  // The stars, dragged as the editor's rating is to show the patches rated
  // that many or more.
  ImGui::SetCursorScreenPos(ImVec2(box.Max.x + style.ItemSpacing.x, box.Min.y));
  int stars = patches::least_stars(
      patches::parse_search(prefs.metadata_search_query).stars);
  if (star_rating_slider("##stars", stars, "Rating")) {
    prefs.metadata_search_query =
        patches::with_least_stars(prefs.metadata_search_query, stars);
  }
  const bool rating = ImGui::IsItemActive();
  if (ImGui::IsItemDeactivated()) {
    row.focus = true;
  }

  // Left with nothing in it, the row shuts.
  if (box_left && !rating && !row.focus && !is_filtering(context)) {
    row.open = false;
  }
}

} // namespace ui::selector_detail
