#include "patch_save_dialog.hpp"
#include "app/context.hpp"
#include "app/library_actions.hpp"
#include "app/services.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/modal.hpp"
#include "patches/filename_utils.hpp"
#include "patches/save_as_dialog.hpp"

#include <algorithm>
#include <filesystem>
#include <imgui.h>
#include <vector>

namespace ui {
namespace {

std::string filename_error(const std::string &stem) {
  if (stem.empty()) {
    return "Filename cannot be empty.";
  }
  if (patches::sanitize_filename(stem) != stem) {
    return "Filename contains invalid characters.";
  }
  return {};
}

/// The format combo is as wide as its longest name, so none is cut short.
float format_combo_width(const std::vector<formats::SaveFormatInfo> &formats) {
  float width = 0.0f;
  for (const auto &format : formats) {
    width =
        std::max(width, ImGui::CalcTextSize(format.display_name().c_str()).x);
  }
  return width + ImGui::GetFrameHeight() +
         ImGui::GetStyle().FramePadding.x * 2.0f;
}

/// Beside the name.
void format_combo(const char *label, float width, std::string &extension,
                  const std::vector<formats::SaveFormatInfo> &formats) {
  ImGui::SameLine();
  ImGui::SetNextItemWidth(width);
  choice_combo(label, extension, formats,
               &formats::SaveFormatInfo::display_name,
               &formats::SaveFormatInfo::extension);
}

/// Both rows, each starting at the left edge so the labels ImGui puts to
/// their right line up too.
float fields_width() {
  return ImGui::GetContentRegionAvail().x -
         std::max(ImGui::CalcTextSize("Filename").x,
                  ImGui::CalcTextSize("Folder").x) -
         ImGui::GetStyle().ItemInnerSpacing.x;
}

} // namespace

void render_new_patch_prompt(std::optional<AppState::NewPatchPrompt> &prompt) {
  const auto modal = begin_request(prompt, "New Patch", ModalDismiss::Escape);
  if (!modal.visible) {
    return;
  }
  const float format_width = format_combo_width(prompt->formats);
  name_field("##NewPatchName", "Name", prompt->name,
             ImGui::GetContentRegionAvail().x - format_width -
                 ImGui::GetStyle().ItemSpacing.x);
  format_combo("##NewPatchFormat", format_width, prompt->extension,
               prompt->formats);
  const std::string error = patches::new_patch_name_error(
      prompt->name, prompt->extension, prompt->folder);
  // The empty field the dialog opens with is not a mistake yet; its hint says
  // what belongs there.
  warning_line(prompt->name.empty() ? std::string_view()
                                    : std::string_view(error));
  if (const auto answer = end_request(prompt, modal, "Create", error.empty())) {
    answer->on_confirm(answer->name, answer->extension);
  }
}

std::optional<AppState::PatchSaveRequest>
render_patch_save_dialog(const char *title, const char *primary_label,
                         std::optional<AppState::PatchSaveRequest> &request,
                         const patches::PatchSession &session) {
  // Wider than the other dialogs: the name shares its row with the format.
  const auto modal =
      begin_request(request, title, ModalDismiss::Escape, kDialogWidth * 1.25f);
  if (!modal.visible) {
    return std::nullopt;
  }
  const auto formats = session.save_formats();
  const float width = fields_width();
  const float row_width = width - ImGui::GetStyle().ItemSpacing.x;
  const float name_width =
      std::max(row_width - format_combo_width(formats), row_width * 0.3f);
  const bool entered = name_field(
      "##patch_save_stem", nullptr, request->stem, name_width,
      ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
  // The label belongs to the row, so it rides on the last field in it.
  format_combo("Filename", row_width - name_width, request->extension, formats);

  const auto &workspace = session.repository().workspace();
  const auto folders = patches::save_as_folder_choices(workspace.folders());
  if (patches::save_as_shows_folder_choice(folders)) {
    ImGui::SetNextItemWidth(width);
    choice_combo(
        "Folder", request->folder, folders,
        [&workspace](const auto &folder) {
          return workspace.display_name(folder);
        },
        &megatoy::workspace::Folder::path);
  }

  const std::string error = filename_error(request->stem);
  request->overwrites =
      error.empty() && !request->folder.empty() &&
      std::filesystem::exists(patches::save_as_target_path(
          request->folder, request->stem, request->extension));
  warning_line(request->overwrites
                   ? "A patch with this name exists and will be overwritten."
                   : error);
  return end_request(request, modal,
                     request->overwrites ? "Overwrite" : primary_label,
                     error.empty(), entered);
}

void render_patch_duplicate_dialog(AppContext &ctx) {
  if (const auto answer = render_patch_save_dialog(
          "Duplicate", "Duplicate", ctx.state.patch_duplicate_state.dialog,
          ctx.services.patch_session)) {
    app::save_patch_duplicate(ctx, *answer);
  }
}

} // namespace ui
