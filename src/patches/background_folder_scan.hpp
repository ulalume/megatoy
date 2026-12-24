#pragma once

#include "patches/patch_repository.hpp"
#include <atomic>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace patches {

/// Lists a folder on a worker thread before it joins the workspace, for
/// PatchRepository::reuse(). The worker touches only ScanProgress and its own
/// tree; all but scan() is for the UI thread. Desktop only.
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

/// `folder` as a storage lists it. `root_label` is the label the workspace will
/// give the folder; under another one the banks are parsed again.
std::vector<PatchEntry> scan(const std::filesystem::path &folder,
                             const std::string &root_label,
                             ScanProgress &progress);

/**
 * Start listing `folder` on a worker thread.
 *
 * Returns false, having done nothing, when a scan is already running.
 * `on_complete` runs on the UI thread from `poll_completion`, exactly once,
 * with nothing when the scan was cancelled.
 */
using OnComplete = std::function<void(std::optional<std::vector<PatchEntry>>)>;
bool begin(const std::filesystem::path &folder, OnComplete on_complete);

Status status();
void request_cancel();

/// Join a finished worker and run its callback. Called every frame.
void poll_completion();

/// Cancel and join a running scan without running its callback.
void shutdown();

} // namespace background_folder_scan

} // namespace patches
