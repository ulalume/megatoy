#pragma once

#include "audio/audio_manager.hpp"
#include "patches/patch_session.hpp"
#include "platform/std_file_system.hpp"
#include "preferences/preference_manager.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"
#include "support/silent_transport.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "system/path_service.hpp"

#include <filesystem>
#include <memory>
#include <string>

namespace session_tests {

/// A session with one workspace folder. Everything lives under a temporary
/// root, the configuration and the built-in presets too, so a test run can
/// never touch the developer's real preferences or patches.
struct Environment {
  TempDir root;
  std::filesystem::path folder = root / "patches";
  platform::StdFileSystem file_system;
  megatoy::system::PathService directories = own_directories();
  PreferenceManager preferences{directories};
  /// Owned by `audio`.
  SilentTransport *transport = new SilentTransport;
  AudioManager audio{std::unique_ptr<AudioTransport>(transport)};
  patches::PatchSession session{directories, preferences, audio};

  explicit Environment(bool read_only = false) {
    std::filesystem::create_directories(folder);
    CHECK(preferences.add_workspace_folder(folder));
    if (read_only) {
      set_read_only();
    }
    session.sync_workspace();
  }

  /// What the repository would list `path` as, whether or not it is there.
  patches::PatchEntry entry(const std::filesystem::path &path,
                            bool directory = false) const {
    return {.name = path.stem().string(),
            .relative_path = relative(path),
            .full_path = path,
            .is_directory = directory};
  }

  patches::PatchEntry entry_at(const std::filesystem::path &path) const {
    return ::entry_at(session.repository(), path);
  }

  std::string relative(const std::filesystem::path &path) const {
    return relative_of(session.repository(), path);
  }

  patches::PatchDocument &open(const std::filesystem::path &path) {
    return *session.find_document(session.open_document({}, path));
  }

  void set_read_only() { ::set_read_only(preferences.workspace(), folder); }

private:
  /// The presets beside the executable differ by system; here there is one,
  /// "init.dmp".
  megatoy::system::PathService own_directories() {
    megatoy::system::PathService service(file_system, root / "config");
    const auto presets = root / "presets";
    add_patch(presets / "init.dmp");
    const_cast<megatoy::system::DirectoryPaths &>(service.paths())
        .builtin_presets_root = presets;
    return service;
  }
};

/// A session that opened the patch a fresh launch does.
struct LaunchedEnvironment : Environment {
  LaunchedEnvironment() { session.initialize_patch_defaults(); }
};

} // namespace session_tests
