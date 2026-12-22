#pragma once

namespace ui {

struct UiContext;

/// Audio buffer sizes the Sound tab offers, in frames, smallest first.
inline constexpr int kAudioBufferChoices[] = {128, 256, 384, 512, 1024, 2048};

void render_preferences_window(const char *title, UiContext &ctx);

} // namespace ui
