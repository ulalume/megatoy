#include "keyboard_typing.hpp"
#include "app/services.hpp"
#include "typing_keyboard_layout.hpp"
#include <algorithm>
#include <map>
#include <utility>
#include <vector>

namespace ui {

namespace {

/// The places held when typing was last checked.
std::map<SDL_Scancode, bool> key_pressed_last_frame;

/// Set by keep_typing_quiet() until typing is next checked.
bool quiet_at_next_check = false;

bool is_down(SDL_Scancode place) {
  int count = 0;
  const bool *held = SDL_GetKeyboardState(&count);
  return place < count && held[place];
}

/// Moves `octave` a step, within 0..7, as either of its keys goes down. Kept
/// `quiet`, it only sees the keys go down.
void step_octave(const OctavePlaces &keys, int &octave, bool quiet) {
  const auto went_down = [](SDL_Scancode place) {
    if (place == SDL_SCANCODE_UNKNOWN) {
      return false;
    }
    const bool pressed_now = is_down(place);
    const bool was_pressed =
        std::exchange(key_pressed_last_frame[place], pressed_now);
    return pressed_now && !was_pressed;
  };
  if (went_down(keys.first) && !quiet && octave > 0) {
    octave--;
  }
  if (went_down(keys.second) && !quiet && octave < 7) {
    octave++;
  }
}

} // namespace

std::map<SDL_Scancode, ym2612::Note>
create_key_mappings(Scale scale, Key key, uint8_t selected_octave,
                    const TypingLayout &keyboard) {
  const auto notes = keys_from_scale_and_key(scale, key);

  std::map<SDL_Scancode, ym2612::Note> key_mappings;
  std::size_t count = 0;
  for (std::size_t slot = 0; slot < keyboard.size(); ++slot) {
    if (scale != Scale::CHROMATIC && !is_white_key(all_keys[slot % 12])) {
      continue;
    }
    if (keyboard[slot] == SDL_SCANCODE_UNKNOWN) {
      break;
    }
    const Key note = notes[count % notes.size()];
    // The scale has come round to a lower note: the next octave begins.
    if (count != 0 && notes[(count - 1) % notes.size()] > note) {
      selected_octave++;
    }
    key_mappings.insert({keyboard[slot], {selected_octave, note}});
    ++count;
  }
  return key_mappings;
}

void keep_typing_quiet() { quiet_at_next_check = true; }

void check_keyboard_typing(
    AppContext &ctx, const std::vector<TypingKeys> &keyboards,
    const std::map<SDL_Scancode, ym2612::Note> &key_mappings) {
  auto &prefs = ctx.state.prefs;
  auto &held = ctx.state.input_state.active_keyboard_notes;
  const bool quiet = std::exchange(quiet_at_next_check, false);

  step_octave(keyboards[0].octave, prefs.midi_keyboard_typing_octave, quiet);
  if (keyboards.size() > 1) {
    step_octave(keyboards[1].octave, prefs.midi_keyboard_typing_upper_octave,
                quiet);
  }

  const auto another_key_holds = [&held](const ym2612::Note &note) {
    return std::any_of(held.begin(), held.end(), [&note](const auto &entry) {
      return entry.second == note;
    });
  };

  for (auto it = held.begin(); it != held.end();) {
    const auto place = static_cast<SDL_Scancode>(it->first);
    if (is_down(place)) {
      ++it;
      continue;
    }
    const ym2612::Note note = it->second;
    key_pressed_last_frame[place] = false;
    it = held.erase(it);
    if (!another_key_holds(note)) {
      ctx.services.audio_manager.submit(audio::AudioCommand::note_off(note));
    }
  }

  for (const auto &[place, note] : key_mappings) {
    const bool pressed_now = is_down(place);
    const bool was_pressed =
        std::exchange(key_pressed_last_frame[place], pressed_now);
    if (pressed_now && !was_pressed && !quiet) {
      if (!another_key_holds(note)) {
        ctx.services.patch_player.note_on(note);
      }
      held[static_cast<int>(place)] = note;
    }
  }
}

} // namespace ui
