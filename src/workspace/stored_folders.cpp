#include "workspace/stored_folders.hpp"

#include "core/files.hpp"
#include "core/status.hpp"
#include "platform/path_service.hpp"
#include "platform/web/storage.hpp"
#include "workspace/workspace.hpp"

#include <string>
#include <system_error>
#include <vector>

namespace megatoy::workspace {

namespace {

std::vector<std::filesystem::path>
directories_in(const std::filesystem::path &root) {
  std::vector<std::filesystem::path> directories;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(root, ec), end; !ec && it != end;
       it.increment(ec)) {
    std::error_code type_error;
    if (it->is_directory(type_error)) {
      directories.push_back(it->path());
    }
  }
  return directories;
}

} // namespace

std::filesystem::path my_patches_folder() {
  return platform::PathService::web_storage_root() / "My Patches";
}

bool add_stored_folders(Workspace &workspace) {
  if (platform::web::storage_load_failed()) {
    status::error(
        "Could not read browser storage -- running without saving. Your "
        "stored patches are untouched; reload to retry.",
        status::lasts::kUntilClosed);
  }

  const auto root = platform::PathService::web_storage_root();
  const auto home = my_patches_folder();
  std::error_code ec;
  bool written = std::filesystem::create_directories(home, ec);
  if (ec) {
    status::error(
        "Persistent storage unavailable -- changes will not survive a "
        "reload. (" +
            ec.message() + ")",
        status::lasts::kUntilClosed);
    return false;
  }

  // What a page closed during an import left.
  for (const auto &directory : directories_in(root)) {
    if (directory.filename().string().starts_with(
            platform::web::kStagingPrefix)) {
      std::filesystem::remove_all(directory, ec);
      written = true;
    }
  }

  // Storage has just handed these back. Only a folder directly inside the
  // root is one this app deletes.
  for (const auto &deleted : platform::web::pending_deletions()) {
    if (files::paths_equal(deleted.parent_path(), root)) {
      std::filesystem::remove_all(deleted, ec);
    }
    written = true;
  }

  // The folders imported earlier are in the settings, which may be gone.
  bool changed = !workspace.contains(home) && workspace.add(home);
  for (const auto &directory : directories_in(root)) {
    if (!directory.filename().string().starts_with(".") &&
        !workspace.contains(directory)) {
      changed |= workspace.add(directory);
    }
  }

  if (changed || written) {
    platform::web::request_storage_persist();
  }
  return changed;
}

} // namespace megatoy::workspace
