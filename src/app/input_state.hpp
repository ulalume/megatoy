#pragma once

#include "ym2612/note.hpp"
#include <map>

struct InputState {
  /// The note each typed key held started, by its scancode.
  std::map<int, ym2612::Note> active_keyboard_notes;
};
