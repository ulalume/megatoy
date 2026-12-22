#pragma once

#include "app/context.hpp"
#include <cstddef>
#include <filesystem>

namespace app {

/// A file or folder dropped where nothing else takes it. A folder joins the
/// workspace; a file's patch opens in the editor, after a pick where it holds
/// several.
void handle_drop(AppContext &ctx, const std::filesystem::path &path);
/// A file dropped onto one place: its patch goes to `apply`, after a pick
/// where it holds several.
void handle_drop_into(AppContext &ctx, const std::filesystem::path &path,
                      AppState::DropState::ApplyPatch apply);

/// The patch at `index` was picked from the file that waits in
/// AppState::drop_state.
void apply_dropped_patch(AppContext &ctx, std::size_t index);
void cancel_drop(AppContext &ctx);

} // namespace app
