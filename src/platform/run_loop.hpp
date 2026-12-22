#pragma once

#include "platform/platform_config.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include <emscripten.h>
#endif

namespace platform {

/// Calls `run_frame` with `app` until it returns false. The browser does so
/// after this returns, so there `app` must have static storage.
template <typename App> void run_main_loop(App &app, bool (*run_frame)(App &)) {
#if defined(MEGATOY_PLATFORM_WEB)
  static bool (*frame)(App &);
  frame = run_frame;
  const auto trampoline = [](void *arg) {
    if (!frame(*static_cast<App *>(arg))) {
      emscripten_cancel_main_loop();
    }
  };
  // Not simulate_infinite_loop: it leaves main() by an exception, which with
  // wasm exceptions runs the destructors of what main() holds. The runtime
  // stays resident (EXIT_RUNTIME=0).
  emscripten_set_main_loop_arg(trampoline, &app, 0, false);
#else
  while (run_frame(app)) {
  }
#endif
}

} // namespace platform
