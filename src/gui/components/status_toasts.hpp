#pragma once

namespace ui {

/// Draws the notifications in the bottom-right corner. Called once a frame,
/// after the windows, to be on top of them.
void render_status_toasts();

} // namespace ui
