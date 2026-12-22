#pragma once

#include "platform/platform_config.hpp"
#include "preferences_data.hpp"
#include "system/path_service.hpp"
#include "workspace/workspace.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

/**
 * Persisted application settings.
 *
 * The workspace folder list lives here because every change to it has to be
 * written back immediately -- a folder the user added should still be there
 * after a crash.
 */
class PreferenceManager {
public:
  using UIPreferences = ::UIPreferences;

  explicit PreferenceManager(megatoy::system::PathService &paths);

  megatoy::workspace::Workspace &workspace() { return workspace_; }
  const megatoy::workspace::Workspace &workspace() const { return workspace_; }

  bool add_workspace_folder(const std::filesystem::path &path);
  bool remove_workspace_folder(const std::filesystem::path &path);
  /// Follow a workspace folder that was renamed on disk. `from` must be a
  /// path taken from workspace().folders().
  bool rename_workspace_folder(const std::filesystem::path &from,
                               const std::filesystem::path &to);
  bool workspace_folder_is_protected(const std::filesystem::path &path) const;
  bool reorder_workspace_folder(std::size_t from, std::size_t to);
  bool refresh_workspace_availability();

  using ConfirmReplace = std::function<void(const std::string &message,
                                            std::function<void()> proceed)>;
#if !defined(MEGATOY_PLATFORM_WEB)
  /**
   * Check that `chosen`, a folder on disk, may join the workspace, and hand
   * it to `admitted` as the path add_workspace_folder() will store.
   *
   * A folder already inside one in the workspace is turned away. One holding
   * folders in the workspace takes their place once added, so `confirm` first
   * has the user agree to `message` and call `proceed`; without `confirm` it
   * is turned away too.
   */
  void check_chosen_workspace_folder(
      const std::filesystem::path &chosen, ConfirmReplace confirm,
      std::function<void(const std::filesystem::path &folder)> admitted);
#endif

  /// True when adding a folder copies it rather than referencing it.
  static bool folder_add_is_import();

  bool show_builtin_presets() const { return data_.show_builtin_presets; }
  void set_show_builtin_presets(bool show) {
    keep(data_.show_builtin_presets, show);
  }

  /// Starting directory for the next save/export dialog.
  std::filesystem::path last_save_directory() const;
  void set_last_save_directory(const std::filesystem::path &path);
  const std::string &last_patch_path() const { return data_.last_patch_path; }
  void set_last_patch_path(const std::string &path) {
    keep(data_.last_patch_path, path);
  }
  const std::vector<OpenPatchRecord> &open_patches() const {
    return data_.open_patches;
  }
  int active_open_patch() const { return data_.active_open_patch; }
  void set_open_patches(std::vector<OpenPatchRecord> patches, int active);

  /// The version whose change log the user has already been offered.
  const std::string &last_seen_version() const {
    return data_.last_seen_version;
  }
  void set_last_seen_version(const std::string &version) {
    keep(data_.last_seen_version, version);
  }

  std::filesystem::path get_imgui_ini_file() const {
    return paths_.paths().imgui_ini_file;
  }

  ui::styles::ThemeId theme() const { return data_.theme; }
  void set_theme(ui::styles::ThemeId theme) { keep(data_.theme, theme); }

  const UIPreferences &ui_preferences() const { return data_.ui_preferences; }
  void set_ui_preferences(const UIPreferences &preferences) {
    keep(data_.ui_preferences, preferences);
  }

  bool save_preferences();
  bool load_preferences();

  bool is_initialized() const { return directories_initialized_; }

private:
  PreferenceManager(const PreferenceManager &) = delete;
  PreferenceManager &operator=(const PreferenceManager &) = delete;

  /// Changes one of data_'s settings and saves, unless it is `value` already.
  template <class T> void keep(T &setting, const T &value) {
    if (setting != value) {
      setting = value;
      save_preferences();
    }
  }

  megatoy::system::PathService &paths_;
  bool directories_initialized_;
  megatoy::workspace::Workspace workspace_;
  /// Everything else; its folder list is only set from workspace_ to be saved.
  PreferenceData data_;
};
