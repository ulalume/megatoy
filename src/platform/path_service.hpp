#pragma once

#include <filesystem>

namespace platform {

/// The paths of the app's own: its settings and the presets it ships with. The
/// patches are in the workspace's folders.
struct DirectoryPaths {
  std::filesystem::path builtin_presets_root;
  /// The user's ratings and icons for the built-in presets, laid over the
  /// sidecars they ship with.
  std::filesystem::path builtin_presets_metadata;
  std::filesystem::path preferences_file;
  std::filesystem::path imgui_ini_file;
};

class PathService {
public:
  /**
   * @param config_root Overrides where preferences.json and imgui.ini live.
   *                    Tests pass a temporary directory so they cannot
   *                    overwrite the real user configuration.
   */
  explicit PathService(
      std::filesystem::path config_root = {},
      std::filesystem::path builtin_presets = builtin_presets_directory());

  const DirectoryPaths &paths() const { return paths_; }

  /// Create the configuration directory. Patch folders belong to the user.
  bool ensure_directories() const;

  static std::filesystem::path builtin_presets_directory();
  static std::filesystem::path preferences_file_path();
  static std::filesystem::path imgui_ini_file_path();

  /// Where a save or export dialog starts when nothing better is known.
  static std::filesystem::path default_documents_directory();

  /**
   * Root of the browser's persistent storage (an IDBFS mount backed by
   * IndexedDB). Imported folders and newly saved patches live under here.
   *
   * Empty on desktop, where patches live wherever the user keeps them.
   */
  static std::filesystem::path web_storage_root();

private:
  DirectoryPaths paths_;
};

} // namespace platform
