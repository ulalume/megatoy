#pragma once

#include "ym2612/types.hpp"

#include <ym2612_eg/ym2612_eg.hpp>

#include <cstdint>

/// An operator's envelope as ym2612_eg simulates it from its settings.
namespace ym2612 {

/// The note every envelope graph is drawn at unless the user picks another.
inline constexpr int kDefaultReferenceMidiNote = 60; // middle C
/// C0 to B7: the octaves with an F-num block of their own.
inline constexpr int kMinReferenceMidiNote = 12;  // C0
inline constexpr int kMaxReferenceMidiNote = 107; // B7

/// Clamped into [kMinReferenceMidiNote, kMaxReferenceMidiNote].
void set_reference_midi_note(int midi_note);
int reference_midi_note();
ym2612_eg::NotePitch reference_pitch();

/// What the chip is given to play the note.
ym2612_eg::NotePitch pitch_of(int midi_note);

/// megatoy stores the SSG-EG enable bit and the 3-bit shape separately; the
/// chip register (and ym2612_eg) wants one nibble:
/// bit3 enable, bit2 attack, bit1 alternate, bit0 hold.
uint8_t packed_ssg(const OperatorSettings &op);

ym2612_eg::OperatorParams to_operator_params(const OperatorSettings &op);

} // namespace ym2612
