#include "preference_manager.hpp"

#include "core/status.hpp"

#include "platform/host.hpp"
#include "platform/platform_config.hpp"
#include "preference_storage.hpp"
#include "workspace/path_policy.hpp"
#include <system_error>
#include <utility>

PreferenceManager::PreferenceManager(megatoy::system::PathService &paths)
    : paths_(paths), directories_initialized_(paths.ensure_directories()) {
  load_preferences();

  if (platform::host::seed_workspace(workspace_)) {
    save_preferences();
  }
}

bool PreferenceManager::add_workspace_folder(
    const std::filesystem::path &path) {
  if (!workspace_.add(path)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::remove_workspace_folder(
    const std::filesystem::path &path) {
  if (workspace_folder_is_protected(path)) {
    megatoy::status::error("\"My Patches\" cannot be removed.");
    return false;
  }
  if (!workspace_.remove(path)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::rename_workspace_folder(
    const std::filesystem::path &from, const std::filesystem::path &to) {
  if (workspace_folder_is_protected(from)) {
    return false;
  }
  if (!workspace_.rename(from, to)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::workspace_folder_is_protected(
    const std::filesystem::path &path) const {
  const auto required = platform::host::required_workspace_folder();
  return !required.empty() && megatoy::workspace::paths_equal(path, required);
}

bool PreferenceManager::reorder_workspace_folder(std::size_t from,
                                                 std::size_t to) {
  if (!workspace_.reorder(from, to)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::refresh_workspace_availability() {
  return workspace_.refresh();
}

bool PreferenceManager::folder_add_is_import() {
  return megatoy::platform::is_web();
}

#if !defined(MEGATOY_PLATFORM_WEB)
void PreferenceManager::check_chosen_workspace_folder(
    const std::filesystem::path &chosen, ConfirmReplace confirm,
    std::function<void(const std::filesystem::path &folder)> admitted) {
  const auto folder = megatoy::workspace::normalize_path(chosen);
  const std::string folder_name = folder.filename().string();
  if (const auto *outer = workspace_.enclosing(folder)) {
    megatoy::status::warning("\"" + folder_name +
                                 "\" is already in the workspace, inside \"" +
                                 outer->name + "\".",
                             megatoy::status::lasts::kMedium);
    return;
  }
  const auto inside = workspace_.enclosed_by(folder);
  std::string replaced;
  for (const auto *inner : inside) {
    if (workspace_folder_is_protected(inner->path)) {
      megatoy::status::warning("\"" + folder_name + "\" holds \"" +
                                   inner->name +
                                   "\", which cannot leave the workspace.",
                               megatoy::status::lasts::kMedium);
      return;
    }
    replaced += (replaced.empty() ? "\"" : ", \"") + inner->name + "\"";
  }

  if (inside.empty()) {
    admitted(folder);
    return;
  }
  if (!confirm) {
    megatoy::status::warning("\"" + folder_name +
                                 "\" holds folders already in the workspace.",
                             megatoy::status::lasts::kMedium);
    return;
  }
  confirm("\"" + folder_name + "\" holds " + replaced +
              ", already in the workspace. Merge " +
              (inside.size() == 1 ? "it" : "them") + " into \"" + folder_name +
              "\"?\n\nRatings and icons are kept.",
          [folder, admitted = std::move(admitted)]() { admitted(folder); });
}
#endif

std::filesystem::path PreferenceManager::last_save_directory() const {
  std::error_code ec;
  if (std::filesystem::is_directory(data_.last_save_directory, ec)) {
    return data_.last_save_directory;
  }
  if (auto folder = workspace_.default_save_folder()) {
    return *folder;
  }
  return megatoy::system::PathService::default_documents_directory();
}

void PreferenceManager::set_last_save_directory(
    const std::filesystem::path &path) {
  if (!path.empty()) {
    keep(data_.last_save_directory, path);
  }
}

void PreferenceManager::set_open_patches(std::vector<OpenPatchRecord> patches,
                                         int active) {
  if (patches == data_.open_patches && active == data_.active_open_patch) {
    return;
  }
  data_.open_patches = std::move(patches);
  data_.active_open_patch = active;
  save_preferences();
}

bool PreferenceManager::save_preferences() {
  data_.workspace_folders = workspace_.paths();
  return store_preferences(paths_.paths().preferences_file,
                           paths_.file_system(), data_);
}

bool PreferenceManager::load_preferences() {
  PreferenceData data = data_;
  data.workspace_folders = workspace_.paths();
  if (!load_stored_preferences(paths_.paths().preferences_file,
                               paths_.file_system(), data)) {
    return false;
  }
  data_ = std::move(data);
  workspace_.set_paths(data_.workspace_folders);
  return true;
}
