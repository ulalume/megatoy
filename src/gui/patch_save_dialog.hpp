#pragma once

// Where a patch goes: its name, its format, and the folder when there is a
// choice of them. Asked for in a modal wherever no native file dialog exists.

#include "app/state.hpp"

struct AppContext;
namespace patches {
class PatchSession;
}

namespace ui {

/// Draw the dialog while its state asks for it. `primary_label` names the
/// confirm button until it turns into Overwrite. True once it is confirmed,
/// with the answer in `state`.
bool render_patch_save_dialog(const char *title, const char *primary_label,
                              AppState::PatchSaveDialogState &state,
                              const patches::PatchSession &session);

/// The name, format and folder of a copy, asked for outside the browser
/// window the menu item was clicked in.
void render_patch_duplicate_dialog(AppContext &ctx);

} // namespace ui
