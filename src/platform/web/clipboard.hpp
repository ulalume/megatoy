#pragma once

struct SDL_Window;

namespace platform::web {

/// Has what the browser is told to paste reach `window`: the text becomes SDL's
/// clipboard, which is the page's own, and Ctrl+V follows it.
void follow_paste(SDL_Window *window);

/// Puts `text` in SDL's clipboard and the browser's.
void set_clipboard_text(const char *text);

} // namespace platform::web
