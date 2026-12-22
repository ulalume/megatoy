#pragma once

#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "platform/web/flush_queue.hpp"

namespace platform::web {

/// True when browser storage could not be populated at startup.
bool storage_load_failed();

/// Flushes browser filesystem mutations to IndexedDB, after any flush already
/// running. `done` runs on the main thread, on a later frame.
void flush_storage(FlushQueue::Done done);

/// flush_storage() after a short debounce, telling the user if it fails.
void request_storage_persist();

} // namespace platform::web

#endif
