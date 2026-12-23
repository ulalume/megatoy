#pragma once

#include "app/context.hpp"
#include "core/types.hpp"
#include "typing_keyboard_layout.hpp"
#include "ym2612/note.hpp"
#include <map>
#include <vector>

namespace ui {

/// The note of each key of one keyboard: the scale's notes from its key note
/// in `selected_octave`, on every key for the chromatic scale and on the
/// white notes' keys for any other, up to the first of those without a place.
std::map<SDL_Scancode, ym2612::Note>
create_key_mappings(Scale scale, Key key, uint8_t selected_octave,
                    const TypingLayout &keyboard);

/**
 * Keeps typing quiet at its next check: a key that goes down by then starts
 * no note and moves no octave, however long it stays down. Called each frame
 * the keys are for something else, such as text or a shortcut.
 */
void keep_typing_quiet();

/// Turns notes on and off as their keys go down and up, and moves the octaves
/// of `keyboards` in the preferences with their keys. A note two keys play
/// sounds once, from the first key down to the last one up.
void check_keyboard_typing(
    AppContext &ctx, const std::vector<TypingKeys> &keyboards,
    const std::map<SDL_Scancode, ym2612::Note> &key_mappings);

} // namespace ui
