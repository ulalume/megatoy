#include "ym2612/envelope_curve.hpp"

#include "ym2612/note.hpp"
#include <algorithm>

namespace ym2612 {
namespace {

int g_reference_midi_note = kDefaultReferenceMidiNote;

} // namespace

void set_reference_midi_note(int midi_note) {
  g_reference_midi_note =
      std::clamp(midi_note, kMinReferenceMidiNote, kMaxReferenceMidiNote);
}

int reference_midi_note() { return g_reference_midi_note; }

ym2612_eg::NotePitch reference_pitch() {
  return pitch_of(g_reference_midi_note);
}

ym2612_eg::NotePitch pitch_of(int midi_note) {
  const auto [fnum, block] = frequency_with_bend(
      Note::from_midi_note(static_cast<uint8_t>(midi_note)), 0.0f);
  return {fnum, block};
}

uint8_t packed_ssg(const OperatorSettings &op) {
  // As Channel::write_operator() writes $90-$9F: the shape bits stay while the
  // enable bit is clear, where they do nothing.
  return static_cast<uint8_t>((op.ssg_enable ? 0x08 : 0x00) |
                              (op.ssg_type_envelope_control & 0x07));
}

ym2612_eg::OperatorParams to_operator_params(const OperatorSettings &op) {
  ym2612_eg::OperatorParams params;
  params.ar = static_cast<uint8_t>(op.attack_rate & 0x1F);
  params.dr = static_cast<uint8_t>(op.decay_rate & 0x1F);
  params.sr = static_cast<uint8_t>(op.sustain_rate & 0x1F);
  params.rr = static_cast<uint8_t>(op.release_rate & 0x0F);
  params.sl = static_cast<uint8_t>(op.sustain_level & 0x0F);
  params.tl = static_cast<uint8_t>(op.total_level & 0x7F);
  params.ks = static_cast<uint8_t>(op.key_scale & 0x03);
  params.ssg = packed_ssg(op);
  return params;
}

} // namespace ym2612
