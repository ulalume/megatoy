#include "platform/web/web_folder_delete.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "platform/web/local_storage.hpp"
#include "platform/web/web_storage_persistence.hpp"

#include <algorithm>
#include <memory>
#include <nlohmann/json.hpp>
#include <system_error>
#include <utility>

namespace platform::web {

namespace {

constexpr const char *kPendingDeletionsKey = "megatoy.pendingFolderDeletions";

struct ActiveDelete {
  std::filesystem::path path;
  std::string name;
  std::function<void(bool, std::string)> on_complete;
};

std::unique_ptr<ActiveDelete> g_active_delete;
bool g_delete_finished = false;

std::vector<std::string> read_pending_list() {
  const auto stored = read_local_storage(kPendingDeletionsKey);
  if (!stored.has_value()) {
    return {};
  }
  // Non-throwing parse: a value mangled by another tool, an older build, or a
  // half-written quota failure must degrade to "no tombstones", never to an
  // exception thrown out of startup.
  const auto json = nlohmann::json::parse(*stored, nullptr, false);
  if (json.is_discarded() || !json.is_array()) {
    return {};
  }

  std::vector<std::string> paths;
  paths.reserve(json.size());
  for (const auto &entry : json) {
    if (!entry.is_string()) {
      continue;
    }
    auto value = entry.get<std::string>();
    if (!value.empty()) {
      paths.push_back(std::move(value));
    }
  }
  return paths;
}

void write_pending_list(const std::vector<std::string> &paths) {
  if (paths.empty()) {
    remove_local_storage(kPendingDeletionsKey);
    return;
  }
  write_local_storage(kPendingDeletionsKey, nlohmann::json(paths).dump());
}

/// A failed flush keeps the tombstone: the next startup replays the deletion
/// rather than letting IndexedDB hand the folder back.
void finish_active(bool ok, const std::string &error) {
  const auto active = std::exchange(g_active_delete, nullptr);
  g_delete_finished = true;
  if (ok) {
    clear_pending_deletion(active->path);
  }
  if (active->on_complete) {
    active->on_complete(ok, error);
  }
}

} // namespace

void add_pending_deletion(const std::filesystem::path &path) {
  auto value = path.string();
  if (value.empty()) {
    return;
  }
  auto paths = read_pending_list();
  if (std::find(paths.begin(), paths.end(), value) != paths.end()) {
    return;
  }
  paths.push_back(std::move(value));
  write_pending_list(paths);
}

void clear_pending_deletion(const std::filesystem::path &path) {
  const auto value = path.string();
  auto paths = read_pending_list();
  const auto tail = std::remove(paths.begin(), paths.end(), value);
  if (tail == paths.end()) {
    return;
  }
  paths.erase(tail, paths.end());
  write_pending_list(paths);
}

std::vector<std::filesystem::path> pending_deletions() {
  std::vector<std::filesystem::path> result;
  for (auto &value : read_pending_list()) {
    result.emplace_back(std::move(value));
  }
  return result;
}

void retire_deletions(const std::vector<std::filesystem::path> &recorded) {
  for (const auto &path : recorded) {
    // One still there was not fully removed (a replay is mid-flight, or
    // removal failed), and one that cannot be checked may be there too; their
    // tombstones stay.
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) {
      clear_pending_deletion(path);
    }
  }
}

bool begin_folder_delete(
    const std::filesystem::path &path,
    std::function<void(bool ok, std::string error)> on_complete) {
  if (g_active_delete) {
    return false;
  }

  auto active = std::make_unique<ActiveDelete>();
  active->path = path;
  active->name = path.filename().string();
  if (active->name.empty()) {
    active->name = path.string();
  }
  active->on_complete = std::move(on_complete);

  // Tombstone first, and only then touch the filesystem: the whole point is
  // that a reload at any instant from here on finds a record of the deletion.
  add_pending_deletion(path);

  std::error_code error;
  std::filesystem::remove_all(path, error);
  if (error) {
    // Whatever was removed before the failure has left MEMFS but not
    // IndexedDB, so the tombstone stays and startup finishes the job.
    if (active->on_complete) {
      active->on_complete(false, error.message());
    }
    return true;
  }

  // MEMFS is already clear, so the UI can show the folder as gone; the flush
  // below is what makes that true after a reload.
  g_active_delete = std::move(active);
  flush_storage(finish_active);
  return true;
}

const std::string *folder_delete_name() {
  return g_active_delete ? &g_active_delete->name : nullptr;
}

bool take_folder_delete_finished() {
  return !g_active_delete && std::exchange(g_delete_finished, false);
}

} // namespace platform::web

#endif
