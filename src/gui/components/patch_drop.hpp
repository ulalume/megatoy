#pragma once

namespace ui {

struct UiContext;

/// Asks which patch to take from a dropped file that holds several.
void render_patch_drop_feedback(UiContext &ctx);

} // namespace ui
