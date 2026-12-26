#pragma once

#include "gui/input/typing_keyboard_layout.hpp"
#include "preferences/preferences_data.hpp"

namespace ui {

/// The user's keys for the keyboards of `layout`, each as a piano with its
/// octave keys under it, the upper keyboard over the lower one.
void render_custom_keys_editor(UIPreferences &prefs,
                               TypingKeyboardLayout layout);

/// Whether a key in it waits for a press.
bool capturing_custom_key();

/// The key in it that waits for a press waits no longer, as when its keyboard
/// goes.
void stop_custom_keys_capture();

} // namespace ui
