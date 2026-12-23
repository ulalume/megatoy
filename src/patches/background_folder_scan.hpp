#pragma once

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace patches {

class PersistentParseCache;

/// Parses a folder on a worker thread before it joins the workspace, to fill
/// the persistent parse cache that the workspace then reads it from. The worker
/// touches only ScanProgress and the cache; all but scan_and_warm() is for the
/// UI thread. Desktop only.
namespace background_folder_scan {

struct ScanProgress {
  std::atomic<std::size_t> files_seen{0};
  std::atomic<std::size_t> containers_parsed{0};
  std::atomic<bool> cancel{false};
  std::atomic<bool> finished{false};
};

struct Status {
  bool active = false;
  std::size_t files_seen = 0;
  std::size_t containers_parsed = 0;
  std::string folder_name;
};

/// Parses every container in `folder` into `cache`. `root_label` is the label
/// the workspace will give the folder; under another one the entries are not
/// found and are parsed again.
void scan_and_warm(const std::filesystem::path &folder,
                   std::string_view root_label, PersistentParseCache *cache,
                   ScanProgress &progress);

/// Cache every later scan warms. Called once at app init.
void configure(PersistentParseCache *cache);

/**
 * Start warming `folder` on a worker thread.
 *
 * Returns false, having done nothing, when a scan is already running.
 * `on_complete` runs on the UI thread from `poll_completion`, exactly once.
 */
bool begin(const std::filesystem::path &folder,
           std::function<void(bool cancelled)> on_complete);

Status status();
void request_cancel();

/// Join a finished worker and run its callback. Called every frame.
void poll_completion();

/// Cancel and join a running scan without running its callback.
void shutdown();

} // namespace background_folder_scan

} // namespace patches
