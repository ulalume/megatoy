#pragma once

#include "app/state.hpp"
#include "gui/menu_row.hpp"
#include "gui/view_state.hpp"
#include "patches/patch_session.hpp"
#include "platform/platform_config.hpp"
#include <functional>
#include <string>

namespace ui {

#if defined(MEGATOY_PLATFORM_WEB)
/// A submenu of every format a patch can be written in, the extension of the
/// one picked given to `download`.
MenuRow download_row(const patches::PatchSession &session,
                     std::function<void(const std::string &)> download);

/// The two ways the active document's patch leaves the editor.
MenuRows save_as_rows(patches::PatchSession &session,
                      AppState::SaveAsState &state);
#endif

/// Asks where to save as `state` requests it.
void render_save_export_popups(patches::PatchSession &session,
                               AppState::SaveAsState &state,
                               SaveAsMenuPlace &menu);

} // namespace ui
