#include "platform/web/web_storage_bootstrap.hpp"

#include "core/status.hpp"
#include "platform/web/web_storage.hpp"
#include "system/path_service.hpp"
#include "workspace/path_policy.hpp"
#include "workspace/workspace.hpp"

#include <string>
#include <system_error>
#include <vector>

namespace platform::web {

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

std::filesystem::path default_workspace_folder() {
  return megatoy::system::PathService::web_storage_root() / "My Patches";
}

bool bootstrap_workspace(megatoy::workspace::Workspace &workspace) {
  if (storage_load_failed()) {
    megatoy::status::error(
        "Could not read browser storage -- running without saving. Your "
        "stored patches are untouched; reload to retry.",
        megatoy::status::lasts::kUntilClosed);
  }

  const auto root = megatoy::system::PathService::web_storage_root();
  const auto home = default_workspace_folder();
  std::error_code ec;
  bool written = std::filesystem::create_directories(home, ec);
  if (ec) {
    megatoy::status::error(
        "Persistent storage unavailable -- changes will not survive a "
        "reload. (" +
            ec.message() + ")",
        megatoy::status::lasts::kUntilClosed);
    return false;
  }

  // What a page closed during an import left.
  for (const auto &directory : directories_in(root)) {
    if (directory.filename().string().starts_with(kStagingPrefix)) {
      std::filesystem::remove_all(directory, ec);
      written = true;
    }
  }

  // Storage has just handed these back. Only a folder directly inside the
  // root is one this app deletes.
  for (const auto &deleted : pending_deletions()) {
    if (megatoy::workspace::paths_equal(deleted.parent_path(), root)) {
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
    request_storage_persist();
  }
  return changed;
}

} // namespace platform::web
