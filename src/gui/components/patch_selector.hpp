#pragma once

namespace ui {

struct UiContext;

/// Drag payload of a browser entry: its repository-relative path.
inline constexpr const char *kPatchEntryPayload = "MEGATOY_PATCH_ENTRY";

void render_patch_selector(const char *title, UiContext &ctx);

} // namespace ui
