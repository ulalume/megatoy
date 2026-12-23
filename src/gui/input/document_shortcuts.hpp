#pragma once

#include <imgui.h>

struct AppContext;

namespace ui {

/// Whether Cmd/Ctrl and `key` alone were pressed, for the app rather than for
/// a text box or a dialog.
bool pressed_with_command(ImGuiKey key);

/// Cmd/Ctrl+W closes the panel that has the keyboard. From an editor window
/// or the browser it closes the active document, the one a click in the
/// browser opens. The browser keeps the key for its own tab.
void handle_close_shortcut(AppContext &ctx);

/// Cmd/Ctrl+N opens an untitled patch. The browser keeps the key for a new
/// window.
void handle_new_shortcut(AppContext &ctx);

} // namespace ui
