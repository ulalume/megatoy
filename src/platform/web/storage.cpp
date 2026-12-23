#include "platform/web/storage.hpp"

#include "core/status.hpp"
#include "platform/web/js_string.hpp"
#include "platform/web/local_storage.hpp"

#include <algorithm>
#include <emscripten.h>
#include <emscripten/eventloop.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <system_error>
#include <utility>

namespace platform::web {

EM_JS_DEPS(megatoy_storage, "$stringToNewUTF8");

// clang-format off
EM_JS(bool, megatoy_storage_load_failed_js, (), {
  return Module.__megatoyStorageLoadFailed === true;
});

EM_JS(void, megatoy_flush_storage_js, (), {
  FS.syncfs(false, function(error) {
    if (error) {
      console.error("megatoy: could not persist browser storage", error);
    }
    Module["_megatoy_storage_flushed"](
        error ? stringToNewUTF8("" + error) : 0);
  });
});
// clang-format on

namespace {

constexpr double kPersistDelayMs = 250.0;
/// Outside the filesystem the folders are deleted from.
constexpr const char *kPendingDeletionsKey = "megatoy.pendingFolderDeletions";

/// The deletions on record as the running flush began: it takes these files
/// out of IndexedDB. One recorded since may be past what it reads.
std::vector<std::filesystem::path> deletions_at_start;

FlushQueue &flush_queue() {
  static FlushQueue queue([] {
    deletions_at_start = pending_deletions();
    megatoy_flush_storage_js();
  });
  return queue;
}

/// The debounced request not yet begun, or 0.
int persist_timer = 0;

std::optional<AwaitedFlush> awaited;

void write_pending_deletions(const std::vector<std::filesystem::path> &paths) {
  write_local_storage(kPendingDeletionsKey, nlohmann::json(paths).dump());
}

/// Takes `flushed` off the record. A folder of the same name imported since
/// is not to be deleted at the next startup.
void clear_pending_deletions(
    const std::vector<std::filesystem::path> &flushed) {
  auto pending = pending_deletions();
  if (std::erase_if(pending, [&flushed](const auto &path) {
        return std::find(flushed.begin(), flushed.end(), path) != flushed.end();
      }) > 0) {
    write_pending_deletions(pending);
  }
}

} // namespace

extern "C" EMSCRIPTEN_KEEPALIVE void megatoy_storage_flushed(char *error) {
  const auto reason = take_js_string(error);
  if (!reason && !storage_load_failed()) {
    clear_pending_deletions(deletions_at_start);
  }
  flush_queue().finished(!reason, reason.value_or(""));
}

bool storage_load_failed() { return megatoy_storage_load_failed_js(); }

void flush_storage(FlushQueue::Done done) {
  flush_queue().request(std::move(done));
}

void request_storage_persist() {
  if (storage_load_failed()) {
    return;
  }
  if (persist_timer != 0) {
    emscripten_clear_timeout(persist_timer);
  }
  persist_timer = emscripten_set_timeout(
      [](void *) {
        persist_timer = 0;
        flush_storage([](bool ok, const std::string &error) {
          if (!ok) {
            megatoy::status::error("Could not persist browser storage: " +
                                       error,
                                   megatoy::status::lasts::kUntilClosed);
          }
        });
      },
      kPersistDelayMs, nullptr);
}

bool begin_awaited_flush(AwaitedFlush flush) {
  if (awaited) {
    return false;
  }
  awaited = std::move(flush);
  flush_storage([](bool ok, const std::string &error) {
    // Over before `done` runs, which may begin the next.
    const auto over = std::exchange(awaited, std::nullopt);
    over->done(ok, error);
  });
  return true;
}

const AwaitedFlush *awaited_flush() { return awaited ? &*awaited : nullptr; }

bool begin_folder_delete(const std::filesystem::path &path,
                         FlushQueue::Done done) {
  if (awaited) {
    return false;
  }
  // Where the storage did not load, the folder is not one it holds.
  if (!storage_load_failed()) {
    auto pending = pending_deletions();
    pending.push_back(path);
    write_pending_deletions(pending);
  }

  std::error_code error;
  std::filesystem::remove_all(path, error);
  if (error) {
    done(false, error.message());
    return true;
  }
  return begin_awaited_flush(
      {.progress = "Deleting \"" + path.filename().string() + "\"...",
       .title = "Deleting Folder",
       .done = std::move(done)});
}

std::vector<std::filesystem::path> pending_deletions() {
  std::vector<std::filesystem::path> paths;
  // Without exceptions: a value that cannot be read is no record.
  const auto json = nlohmann::json::parse(
      read_local_storage(kPendingDeletionsKey).value_or(""), nullptr, false);
  if (json.is_array()) {
    for (const auto &entry : json) {
      if (entry.is_string()) {
        paths.emplace_back(entry.get<std::string>());
      }
    }
  }
  return paths;
}

} // namespace platform::web
