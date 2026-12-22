#pragma once

namespace ui {

struct UiContext;

/// The questions the app asks: about unsaved changes, before it deletes, and
/// for a name.
void render_confirmation_dialog(UiContext &ctx);

} // namespace ui
