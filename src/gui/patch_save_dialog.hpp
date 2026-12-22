#pragma once

// Where a patch goes: its name, its format, and the folder when there is a
// choice of them. Asked for in a modal wherever no native file dialog exists.

#include "app/state.hpp"
#include "formats/patch_registry.hpp"
#include "workspace/workspace.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

struct AppContext;

namespace ui {

/// What was chosen, plus whether a file of that name is being replaced.
using PatchSaveDialogAction = std::function<void(
    const std::filesystem::path &folder, const std::string &stem,
    const std::string &extension, bool overwrite)>;

/// Draw the dialog while its state asks for it. `primary_label` names the
/// confirm button until it turns into Overwrite.
void render_patch_save_dialog(
    const char *title, const char *primary_label,
    AppState::PatchSaveDialogState &state,
    const std::vector<formats::SaveFormatInfo> &formats,
    const megatoy::workspace::Workspace &workspace,
    const PatchSaveDialogAction &on_save);

/// The name, format and folder of a copy, asked for outside the browser
/// window the menu item was clicked in.
void render_patch_duplicate_dialog(AppContext &ctx);

} // namespace ui
