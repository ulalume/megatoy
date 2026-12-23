#pragma once

#include "update/update_checker.hpp"
#include <atomic>
#include <future>
#include <optional>

struct AppState;

namespace ui {

struct AboutDialogState {
  int selected_license = 0;
  /// Where the list and the text do not fit side by side, the text shown in
  /// the list's place.
  bool license_open = false;
  std::atomic<bool> quitting = false;
  /// Valid while a check for updates runs.
  std::future<update::UpdateCheckResult> check;
  std::optional<update::UpdateCheckResult> found;

  /// Dropping `check` waits for its end.
  ~AboutDialogState() { quitting = true; }

  /// A check still running is kept, as dropping it would wait for its end.
  void reset() {
    selected_license = 0;
    license_open = false;
    found.reset();
  }
};

void render_about_dialog(AppState &app, AboutDialogState &state);

} // namespace ui
