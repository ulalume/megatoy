#pragma once

#include <chrono>
#include <filesystem>
#include <memory>
#include <vector>

namespace patches {

/// Notices when anything but hidden entries changes under a set of folders.
/// Notices arrive on a background thread and wait for take_settled_change(). In
/// the browser it never reports.
class FolderWatcher {
public:
  FolderWatcher();
  ~FolderWatcher();
  FolderWatcher(const FolderWatcher &) = delete;
  FolderWatcher &operator=(const FolderWatcher &) = delete;

  /// Watch these folders and everything below them, in place of any before.
  void watch(const std::vector<std::filesystem::path> &folders);

  /**
   * True once something has changed and nothing more has for `quiet`, so a
   * copy of many files is taken as one change. Clears it.
   */
  bool take_settled_change(
      std::chrono::milliseconds quiet = std::chrono::milliseconds(300));

  /**
   * Has the folders left alone while it lives. Windows refuses to rename a
   * folder while anything in it is open, and a notice has the watcher's
   * thread open what it names. On other systems it does nothing.
   */
  class Pause {
  public:
    explicit Pause(FolderWatcher &watcher)
        : watcher_(watcher), folders_(watcher.pause()) {}
    ~Pause() { watcher_.resume(folders_); }
    Pause(const Pause &) = delete;
    Pause &operator=(const Pause &) = delete;

  private:
    FolderWatcher &watcher_;
    std::vector<std::filesystem::path> folders_;
  };

private:
  std::vector<std::filesystem::path> pause();
  void resume(const std::vector<std::filesystem::path> &folders);

  struct Impl;
  std::unique_ptr<Impl> impl_;
};

} // namespace patches
