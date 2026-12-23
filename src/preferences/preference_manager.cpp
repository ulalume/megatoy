#include "preference_manager.hpp"

#include "core/files.hpp"
#include "platform/platform_config.hpp"
#include "preference_storage.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "workspace/stored_folders.hpp"
#endif
#include <system_error>
#include <utility>

PreferenceManager::PreferenceManager(platform::PathService &paths)
    : paths_(paths) {
  paths_.ensure_directories();
  load_preferences();

#if defined(MEGATOY_PLATFORM_WEB)
  if (megatoy::workspace::add_stored_folders(workspace_)) {
    save_preferences();
  }
#endif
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
  if (workspace_folder_is_protected(path) || !workspace_.remove(path)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::rename_workspace_folder(
    const std::filesystem::path &from, const std::filesystem::path &to) {
  if (workspace_folder_is_protected(from) || !workspace_.rename(from, to)) {
    return false;
  }
  save_preferences();
  return true;
}

bool PreferenceManager::workspace_folder_is_protected(
    const std::filesystem::path &path) const {
#if defined(MEGATOY_PLATFORM_WEB)
  return megatoy::files::paths_equal(path,
                                     megatoy::workspace::my_patches_folder());
#else
  (void)path;
  return false;
#endif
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

std::filesystem::path PreferenceManager::last_save_directory() const {
  std::error_code ec;
  if (std::filesystem::is_directory(data_.last_save_directory, ec)) {
    return data_.last_save_directory;
  }
  if (auto folder = workspace_.default_save_folder()) {
    return *folder;
  }
  return platform::PathService::default_documents_directory();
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
  return store_preferences(paths_.paths().preferences_file, data_);
}

bool PreferenceManager::load_preferences() {
  PreferenceData data = data_;
  data.workspace_folders = workspace_.paths();
  if (!load_stored_preferences(paths_.paths().preferences_file, data)) {
    return false;
  }
  data_ = std::move(data);
  workspace_.set_paths(data_.workspace_folders);
  return true;
}
