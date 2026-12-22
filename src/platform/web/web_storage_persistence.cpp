#include "platform/web/web_storage_persistence.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "core/status.hpp"
#include "platform/web/web_folder_delete.hpp"

#include <emscripten.h>
#include <emscripten/eventloop.h>
#include <filesystem>
#include <string>
#include <vector>

namespace platform::web {

EM_JS_DEPS(megatoy_storage_persist, "$stringToNewUTF8");

// clang-format off
EM_JS(bool, megatoy_storage_load_failed_js, (), {
  return Module.__megatoyStorageLoadFailed === true;
});

EM_JS(void, megatoy_flush_storage_js, (), {
  FS.syncfs(false, function(error) {
    var text = 0;
    if (error) {
      console.error("megatoy: could not persist browser storage", error);
      text = stringToNewUTF8("" + error);
    }
    Module["_megatoy_storage_flushed"](text);
    if (text) _free(text);
  });
});
// clang-format on

namespace {

constexpr double kPersistDelayMs = 250.0;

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

} // namespace

extern "C" EMSCRIPTEN_KEEPALIVE void
megatoy_storage_flushed(const char *error) {
  if (error == nullptr) {
    retire_deletions(deletions_at_start);
  }
  flush_queue().finished(error == nullptr, error != nullptr ? error : "");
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

} // namespace platform::web

#endif
