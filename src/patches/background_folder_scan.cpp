#include "patches/background_folder_scan.hpp"

#include "patches/filesystem_patch_storage.hpp"

#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace patches::background_folder_scan {

namespace {

struct ActiveScan {
  std::filesystem::path folder;
  std::string folder_name;
  ScanProgress progress;
  /// The worker's until progress.finished.
  std::vector<PatchEntry> tree;
  OnComplete on_complete;
  std::thread worker;
};

std::unique_ptr<ActiveScan> g_active_scan;

std::string folder_display_name(const std::filesystem::path &folder) {
  auto name = folder.filename().string();
  if (name.empty()) {
    // A trailing separator leaves filename() empty.
    name = folder.parent_path().filename().string();
  }
  if (name.empty()) {
    name = folder.string();
  }
  return name;
}

} // namespace

std::vector<PatchEntry> scan(const std::filesystem::path &folder,
                             const std::string &root_label,
                             ScanProgress &progress) {
  FilesystemPatchStorage storage(folder, root_label, /*writable=*/true);
  storage.set_scan_observer([&progress, &storage](const auto &) {
    progress.files_seen.fetch_add(1, std::memory_order_relaxed);
    progress.containers_parsed.store(storage.containers_parsed(),
                                     std::memory_order_relaxed);
    return !progress.cancel.load(std::memory_order_relaxed);
  });

  std::vector<PatchEntry> tree;
  storage.append_entries(tree);
  progress.containers_parsed.store(storage.containers_parsed(),
                                   std::memory_order_relaxed);
  return tree;
}

bool begin(const std::filesystem::path &folder, OnComplete on_complete) {
  if (g_active_scan) {
    return false;
  }

  auto active = std::make_unique<ActiveScan>();
  active->folder = folder;
  active->folder_name = folder_display_name(folder);
  active->on_complete = std::move(on_complete);

  auto *raw = active.get();
  g_active_scan = std::move(active);
  g_active_scan->worker = std::thread([raw] {
    raw->tree = scan(raw->folder, raw->folder_name, raw->progress);
    raw->progress.finished.store(true, std::memory_order_release);
  });
  return true;
}

Status status() {
  Status result;
  if (!g_active_scan) {
    return result;
  }
  result.active = true;
  result.files_seen =
      g_active_scan->progress.files_seen.load(std::memory_order_relaxed);
  result.containers_parsed =
      g_active_scan->progress.containers_parsed.load(std::memory_order_relaxed);
  result.folder_name = g_active_scan->folder_name;
  return result;
}

void request_cancel() {
  if (g_active_scan) {
    g_active_scan->progress.cancel.store(true, std::memory_order_relaxed);
  }
}

void poll_completion() {
  if (!g_active_scan ||
      !g_active_scan->progress.finished.load(std::memory_order_acquire)) {
    return;
  }

  // Clear the slot before the callback runs: it is on the UI thread and may
  // well start the next scan.
  auto finished = std::move(g_active_scan);
  g_active_scan.reset();
  if (finished->worker.joinable()) {
    finished->worker.join();
  }
  if (finished->on_complete) {
    const bool cancelled =
        finished->progress.cancel.load(std::memory_order_relaxed);
    finished->on_complete(cancelled ? std::nullopt
                                    : std::optional(std::move(finished->tree)));
  }
}

void shutdown() {
  if (!g_active_scan) {
    return;
  }
  g_active_scan->progress.cancel.store(true, std::memory_order_relaxed);
  if (g_active_scan->worker.joinable()) {
    g_active_scan->worker.join();
  }
  g_active_scan.reset();
}

} // namespace patches::background_folder_scan
