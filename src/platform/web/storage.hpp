#pragma once

#include "platform/web/flush_queue.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace platform::web {

/// How the folder an import is written to first is named, beside those it
/// becomes one of.
inline constexpr const char *kStagingPrefix = ".import-tmp-";

/// True when browser storage could not be populated at startup.
bool storage_load_failed();

/// Flushes browser filesystem mutations to IndexedDB, after any flush already
/// running. `done` runs on the main thread, on a later frame.
void flush_storage(FlushQueue::Done done);

/// flush_storage() after a short debounce, telling the user if it fails.
void request_storage_persist();

/// A flush the user waits for behind a modal: a file moved while one runs can
/// make it fail, and `done` may need to know that the change was kept.
struct AwaitedFlush {
  /// What is done, as "Moving \"Bass\"...", and the modal's title.
  std::string progress;
  std::string title = "Saving";
  FlushQueue::Done done;
};

/// False, with nothing done, while another is awaited.
bool begin_awaited_flush(AwaitedFlush flush);
/// Null when none is.
const AwaitedFlush *awaited_flush();

/// Deletes a workspace folder, awaiting the flush: until `done` a reload
/// brings the folder back, so the workspace should keep it. False, with
/// nothing done, while another flush is awaited.
bool begin_folder_delete(const std::filesystem::path &path,
                         FlushQueue::Done done);

/// The folders deleted since the last flush. Each is on record before its
/// files go and until a flush has taken them out of IndexedDB, so that startup
/// can delete it again after a reload in between.
std::vector<std::filesystem::path> pending_deletions();

} // namespace platform::web
