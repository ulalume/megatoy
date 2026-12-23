#pragma once

namespace ui {

/// Shows the background folder scan's progress once it has run for a while, and
/// runs a finished scan's callback. Called every frame.
void render_folder_scan_dialog();

} // namespace ui
