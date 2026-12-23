#pragma once

#include "core/types.hpp"
#include <algorithm>
#include <cmath>
#include <compare>
#include <cstdint>
#include <string>

namespace ym2612 {

struct NoteFrequency {
  uint16_t fnum;
  uint8_t block;
};

inline constexpr uint16_t kCanonicalFnumMin = 644;
inline constexpr uint16_t kCanonicalFnumEnd = kCanonicalFnumMin * 2;
inline constexpr uint16_t kHardwareFnumMax = 0x7ff;

// F-number of each note. With block = octave, MIDI 60 (C4) is middle C at
// F-num 644, block 4.
inline uint16_t fnote_from_key(Key key) {
  constexpr uint16_t fnums[] = {644, 682, 723,  766,  811,  859,
                                910, 965, 1022, 1083, 1147, 1215};
  return fnums[static_cast<uint8_t>(key)];
}

struct Note {
  uint8_t octave;
  Key key;

  /// By pitch, with the octave declared before the key.
  auto operator<=>(const Note &) const = default;

  static Note from_midi_note(uint8_t midi_note) {
    // MIDI 0-11, in octave -1, take the lowest there is.
    const int octave = std::max(midi_note / 12 - 1, 0);
    return Note{static_cast<uint8_t>(octave), all_keys[midi_note % 12]};
  }
  uint8_t midi_note() const {
    return (octave + 1) * 12 + static_cast<uint8_t>(key);
  }
  std::string name() const {
    return key_names[static_cast<uint8_t>(key)] + std::to_string(octave);
  }
};

// Keeps the F-number in the canonical octave, for the note table's precision;
// below block 0 and above block 7 it takes the rest of the hardware's range.
inline NoteFrequency frequency_with_bend(const Note &note,
                                         float bend_semitones) {
  int block = std::min<int>(note.octave, 7);
  double fnum = static_cast<double>(fnote_from_key(note.key)) *
                std::exp2(note.octave - block +
                          static_cast<double>(bend_semitones) / 12.0);

  while (fnum >= kCanonicalFnumEnd && block < 7) {
    fnum *= 0.5;
    ++block;
  }
  while (fnum < kCanonicalFnumMin && block > 0) {
    fnum *= 2.0;
    --block;
  }

  const auto rounded = static_cast<int>(std::lround(fnum));
  return {static_cast<uint16_t>(
              std::clamp(rounded, 0, static_cast<int>(kHardwareFnumMax))),
          static_cast<uint8_t>(block)};
}

} // namespace ym2612
