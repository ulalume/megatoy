#pragma once

// Where a patch goes: its name, its format, and the folder when there is a
// choice of them. Asked for in a modal wherever no native file dialog exists.

#include "app/state.hpp"

#include <optional>

struct AppContext;
namespace patches {
class PatchSession;
}

namespace ui {

void render_new_patch_prompt(std::optional<AppState::NewPatchPrompt> &prompt);

/// Draw the dialog `request` asks for, and return it once it is confirmed.
/// `primary_label` names the confirm button until it turns into Overwrite.
std::optional<AppState::PatchSaveRequest>
render_patch_save_dialog(const char *title, const char *primary_label,
                         std::optional<AppState::PatchSaveRequest> &request,
                         const patches::PatchSession &session);

/// The name, format and folder of a copy, asked for outside the browser
/// window the menu item was clicked in.
void render_patch_duplicate_dialog(AppContext &ctx);

} // namespace ui
