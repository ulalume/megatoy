#pragma once

#include "core/types.hpp"
#include "gui/input/typing_keyboard_layout.hpp"
#include "ym2612/note.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ui {

struct UiContext;

struct MidiKeyboardState {
  /// What the keys, typed and drawn, are worked out from.
  struct Settings {
    Scale scale;
    Key key;
    /// Of each of `keyboards`, the lowest first.
    std::array<int, 2> octaves;
    std::vector<TypingKeys> keyboards;

    bool operator==(const Settings &) const = default;
  };
  /// Those of the keys below, once there are any.
  std::optional<Settings> settings;
  /// The keys this keyboard turned on, under the mouse and the fingers.
  std::vector<ym2612::Note> held_notes;
  /// Each finger on the screen: whether it came down on the keyboard, which
  /// is what lets it play.
  std::map<std::uint64_t, bool> fingers_on_keyboard;

  /// One keyboard typing plays, as the screen shows it.
  struct TypedKeyboard {
    std::map<ym2612::Note, SDL_Scancode> keys;
    /// Its lowest and highest notes, "C4-E5", or nothing without keys.
    std::string range;
  };

  /// Every key typing plays, of all its keyboards.
  std::map<SDL_Scancode, ym2612::Note> key_mappings;
  /// The keyboards typing plays, the lowest first.
  std::vector<TypedKeyboard> typed_keyboards;
  std::vector<Key> scale_keys;
  std::vector<ym2612::Note> display_notes;
  /// Set when the keys typing plays change, so the keyboard scrolls to show
  /// them.
  bool typing_range_moved = false;
};

void render_midi_keyboard(const char *title, UiContext &ctx);

} // namespace ui
