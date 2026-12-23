#include "gui/web_storage_dialogs.hpp"

#include "gui/components/common.hpp"
#include "platform/web/web_folder_import.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <imgui.h>
#include <string>

namespace ui {
namespace {

constexpr const char *kSelectionPopupId = "Import Folder###ImportSelection";
constexpr const char *kConfirmTitle = "Import Folder";
constexpr const char *kProgressTitle = "Importing Folder";
constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoResize |
                                    ImGuiWindowFlags_AlwaysAutoResize;
constexpr ImVec2 kButtonSize(120, 0);

/// A dialog that fits its contents, opened unless it is: re-opening it every
/// frame resets popup state and can swallow clicks. Ended by ImGui::EndPopup()
/// when it returns true.
bool begin_dialog(const char *title) {
  if (!ImGui::IsPopupOpen(title)) {
    ImGui::OpenPopup(title);
  }
  ui::center_next_window();
  if (!ImGui::BeginPopupModal(title, nullptr, kFlags)) {
    return false;
  }
  ui::force_center_window();
  return true;
}

void close_dialog(const char *title) {
  if (ImGui::IsPopupOpen(title) &&
      ImGui::BeginPopupModal(title, nullptr, kFlags)) {
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}

/// `part` of `total`; moves without end while the total is not known.
void progress_bar(std::uint64_t part, std::uint64_t total, bool known = true) {
  const float fraction =
      !known ? static_cast<float>(-1.0 * ImGui::GetTime())
      : total == 0
          ? 0.0f
          : std::clamp(static_cast<float>(part) / static_cast<float>(total),
                       0.0f, 1.0f);
  ImGui::ProgressBar(fraction, ImVec2(360, 0));
}

std::string format_megabytes(std::uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.*f", bytes >= 10 * 1024 * 1024 ? 1 : 2,
                static_cast<double>(bytes) / (1024.0 * 1024.0));
  return text;
}

using namespace platform::web;

void render_selection(const FolderSelectionProgress &selection) {
  if (!begin_dialog(kSelectionPopupId)) {
    return;
  }
  const bool waiting = selection.waiting;
  const auto scanned = static_cast<unsigned long long>(selection.scanned);
  const auto total = static_cast<unsigned long long>(selection.total);
  if (waiting) {
    ImGui::TextUnformatted("Choose a folder to folder.");
    ImGui::TextDisabled("Large folders can take the browser a while to "
                        "read after you choose.");
    ImGui::TextDisabled("You can close this dialog; the import will continue.");
  } else if (total > 0) {
    ImGui::Text("Scanning selection: %llu / %llu files...", scanned, total);
  } else {
    ImGui::Text("Scanning dropped folder: %llu files...", scanned);
  }
  progress_bar(scanned, total, !waiting && total > 0);
  ImGui::Spacing();
  if (ImGui::Button(waiting ? "Close" : "Cancel", kButtonSize)) {
    ImGui::CloseCurrentPopup();
    if (waiting) {
      dismiss_folder_selection();
    } else {
      cancel_folder_selection();
    }
  }
  ImGui::EndPopup();
}

void render_confirmation(const FolderImportProgress &folder) {
  if (!begin_dialog(kConfirmTitle)) {
    return;
  }
  ImGui::TextWrapped(
      "Import %zu files (%s MB) from \"%s\"?", folder.total_files,
      format_megabytes(folder.total_bytes).c_str(), folder.folder_name.c_str());
  if (folder.unrelated_files > 0) {
    ImGui::TextDisabled("%zu unrelated files skipped", folder.unrelated_files);
  }
  if (folder.bytes_left) {
    ImGui::TextDisabled("Browser storage remaining: %s MB",
                        format_megabytes(*folder.bytes_left).c_str());
  }
  ImGui::Spacing();
  const bool cancelled = ImGui::Button("Cancel", kButtonSize);
  ImGui::SameLine();
  if (ImGui::Button("Import", kButtonSize) || cancelled) {
    ImGui::CloseCurrentPopup();
    decide_folder_import(!cancelled);
  }
  ImGui::EndPopup();
}

void render_progress(const FolderImportProgress &folder) {
  if (!begin_dialog(kProgressTitle)) {
    return;
  }
  using Phase = FolderImportProgress::Phase;
  const bool copying = folder.phase == Phase::Copying;
  if (folder.cancelled) {
    ImGui::TextUnformatted("Cancelling...");
  } else {
    ImGui::Text("%s %zu/%zu...",
                copying                             ? "Copying"
                : folder.phase == Phase::Validating ? "Validating"
                                                    : "Saving",
                folder.files, folder.total_files);
  }
  if (copying && folder.total_bytes > 0) {
    progress_bar(folder.bytes, folder.total_bytes);
  } else {
    progress_bar(folder.files, folder.total_files);
  }
  ImGui::Spacing();
  ImGui::BeginDisabled(folder.cancelled);
  if (ImGui::Button("Cancel", kButtonSize)) {
    cancel_folder_import();
  }
  ImGui::EndDisabled();
  ImGui::EndPopup();
}

} // namespace

void render_folder_import_ui() {
  advance_folder_import();
  if (const auto *selection = folder_selection_progress()) {
    render_selection(*selection);
  } else {
    close_dialog(kSelectionPopupId);
  }
  const auto *folder = folder_import_progress();
  if (folder == nullptr) {
    close_dialog(kConfirmTitle);
    close_dialog(kProgressTitle);
  } else if (folder->phase == FolderImportProgress::Phase::Confirming) {
    render_confirmation(*folder);
  } else {
    render_progress(*folder);
  }
}

} // namespace ui
