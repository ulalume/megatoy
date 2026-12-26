#pragma once

namespace ui {

struct UiContext;

/// Audio buffer sizes the Sound page offers, in frames, smallest first.
inline constexpr int kAudioBufferChoices[] = {128, 256, 384, 512, 1024, 2048};

/// Settings, a dialog. While it is open this returns true, and the dialogs
/// it leads to are drawn next, over it, before end_modal().
bool begin_settings_dialog(UiContext &ctx);

} // namespace ui
