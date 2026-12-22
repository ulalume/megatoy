#pragma once

namespace ui {

/// Shows the change log once asked for. Called once per frame, from the same
/// scope every time, as a popup belongs to the window it was opened in.
void render_changelog_dialog(bool &open_requested);

} // namespace ui
