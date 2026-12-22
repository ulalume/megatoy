#pragma once

#include "app/state.hpp"
#include "gui/view_state.hpp"
#include "patches/patch_session.hpp"
#include <optional>
#include <string>

namespace ui {

/// The `Download` submenu: every format a patch can be written in. Returns
/// the one picked, if any.
std::optional<std::string>
download_format_menu(const patches::PatchSession &session);

/// Asks where to save as `state` requests it.
void render_save_export_popups(patches::PatchSession &session,
                               AppState::SaveAsState &state,
                               SaveAsMenuPlace &menu);

} // namespace ui
