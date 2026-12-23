#pragma once

namespace ui {

/// Reads the arrangement saved in the page's storage into ImGui; false when
/// there is none.
bool load_web_layout();

/// Saves ImGui's arrangement there when it changed, at most once a second.
void save_web_layout();

} // namespace ui
