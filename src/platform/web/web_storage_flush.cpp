#include "platform/web/web_storage_flush.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "platform/web/web_storage_persistence.hpp"

#include <memory>
#include <utility>

namespace platform::web {

namespace {

struct ActiveFlush {
  AwaitedFlushProgress progress;
  std::function<void(bool, std::string)> on_complete;
};

std::unique_ptr<ActiveFlush> g_active;
bool g_flush_finished = false;

} // namespace

bool begin_awaited_flush(
    std::string title, std::string detail,
    std::function<void(bool ok, std::string error)> on_complete) {
  if (g_active) {
    return false;
  }
  g_active = std::make_unique<ActiveFlush>(ActiveFlush{
      {std::move(title), std::move(detail)}, std::move(on_complete)});
  flush_storage([](bool ok, const std::string &error) {
    // Clear the slot before the callback runs: it is on the UI thread and may
    // start the next operation.
    const auto active = std::exchange(g_active, nullptr);
    g_flush_finished = true;
    if (active->on_complete) {
      active->on_complete(ok, error);
    }
  });
  return true;
}

const AwaitedFlushProgress *awaited_flush_progress() {
  return g_active ? &g_active->progress : nullptr;
}

bool take_awaited_flush_finished() {
  return !g_active && std::exchange(g_flush_finished, false);
}

} // namespace platform::web

#endif
