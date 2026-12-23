#pragma once

#include "app/patch_player.hpp"
#include "audio/audio_manager.hpp"
#include "patches/patch_session.hpp"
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

/// What the Library calls a document's file; "" without one.
inline std::string file_label(const patches::PatchSession &session,
                              const patches::PatchDocument &document) {
  return session.repository()
      .to_relative_path(document.source().file)
      .generic_string();
}
inline std::string file_label(const patches::PatchSession &session,
                              patches::DocumentId document) {
  return file_label(session, *session.find_document(document));
}
inline std::string file_label(const patches::PatchSession &session) {
  return file_label(session, session.active_document());
}

/// What it calls the patch itself, which can be a part of that file.
inline std::string patch_label(const patches::PatchSession &session,
                               const patches::PatchDocument &document) {
  return session.repository().path_of(document.source());
}
inline std::string patch_label(const patches::PatchSession &session) {
  return patch_label(session, session.active_document());
}

/// Gives the active document another file, or none.
inline void set_file(patches::PatchSession &session,
                     const std::filesystem::path &file) {
  auto snapshot = session.capture_snapshot();
  snapshot.source = {file, {}};
  session.restore_snapshot(snapshot);
}

namespace session_tests {

/// A session with one workspace folder. Everything lives under a temporary
/// root, the configuration and the built-in presets too, so a test run can
/// never touch the developer's real preferences or patches.
struct Environment {
  TempDir root;
  std::filesystem::path folder = root / "patches";
  megatoy::system::PathService directories{root / "config", own_presets()};
  PreferenceManager preferences{directories};
  patches::PatchSession session{directories, preferences};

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
    return *session.find_document(session.open_document({}, {path, {}}));
  }

  void set_read_only() { ::set_read_only(preferences.workspace(), folder); }

private:
  /// The presets beside the executable differ by system; here there is one,
  /// "init.dmp".
  std::filesystem::path own_presets() const {
    const auto presets = root / "presets";
    add_patch(presets / "init.dmp");
    return presets;
  }
};

/// A session that opened the patch a fresh launch does.
struct LaunchedEnvironment : Environment {
  LaunchedEnvironment() { session.initialize_patch_defaults(); }
};

/// The same with the chip that plays it.
struct PlayedEnvironment : LaunchedEnvironment {
  /// Owned by `audio`.
  SilentTransport *transport = new SilentTransport;
  AudioManager audio{std::unique_ptr<AudioTransport>(transport)};
  app::PatchPlayer player{session, audio};
};

} // namespace session_tests
