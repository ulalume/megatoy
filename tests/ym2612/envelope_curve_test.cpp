#include "support/test.hpp"
#include "ym2612/envelope_curve.hpp"

#include <cstdint>

namespace {

using namespace ym2612;
using ym2612_eg::graph::EnvelopeCurve;
using ym2612_eg::graph::EnvelopeCurveCache;
using ym2612_eg::graph::same_envelope;
using ym2612_eg::graph::VoiceCurveCache;

ym2612::OperatorSettings adsr(int ar, int dr, int sl, int sr, int rr, int ks) {
  ym2612::OperatorSettings op;
  op.attack_rate = static_cast<uint8_t>(ar);
  op.decay_rate = static_cast<uint8_t>(dr);
  op.sustain_level = static_cast<uint8_t>(sl);
  op.sustain_rate = static_cast<uint8_t>(sr);
  op.release_rate = static_cast<uint8_t>(rr);
  op.key_scale = static_cast<uint8_t>(ks);
  return op;
}

/// EG_SPEC's worked example: AR=31 TL=0 DR=10 SL=2 SR=5 RR=7, KS=0.
ym2612::OperatorSettings worked_example() { return adsr(31, 10, 2, 5, 7, 0); }

EnvelopeCurve curve_of(const ym2612::OperatorSettings &op,
                       ym2612_eg::NotePitch pitch = reference_pitch()) {
  return ym2612_eg::graph::build_envelope_curve(to_operator_params(op), pitch);
}

/// Asks `cache` for the curve of an operator's graph.
void get(EnvelopeCurveCache &cache, const ym2612::OperatorSettings &op) {
  cache.get(to_operator_params(op), reference_pitch());
}

/// A clock that leaps a whole second every time it is read, which is past
/// every interval the cache's rebuild throttle can ask for.
double g_leaping_ms = 0.0;
double leaping_clock() {
  g_leaping_ms += 1000.0;
  return g_leaping_ms;
}

// ------------------------------------------------------- params conversion

TEST_CASE("registers map straight through") {
  ym2612::OperatorSettings op = worked_example();
  op.key_scale = 2;
  const auto params = to_operator_params(op);
  CHECK(params.ar == 31);
  CHECK(params.dr == 10);
  CHECK(params.sr == 5);
  CHECK(params.rr == 7);
  CHECK(params.sl == 2);
  CHECK(params.tl == 0);
  CHECK(params.ks == 2);
  CHECK(params.ssg == 0);
}

TEST_CASE("ssg bits are packed the way the chip wants them") {
  ym2612::OperatorSettings op;

  // Disabled: the shape bits still go out and are inert while bit3 is clear.
  op.ssg_enable = false;
  op.ssg_type_envelope_control = 5;
  CHECK(packed_ssg(op) == 0x05);
  CHECK((packed_ssg(op) & 0x08) == 0);

  // bit3 enable, bit2 attack, bit1 alternate, bit0 hold.
  op.ssg_enable = true;
  op.ssg_type_envelope_control = 0;
  CHECK(packed_ssg(op) == 0x08);
  op.ssg_type_envelope_control = 1; // hold
  CHECK(packed_ssg(op) == 0x09);
  op.ssg_type_envelope_control = 2; // alternate
  CHECK(packed_ssg(op) == 0x0A);
  op.ssg_type_envelope_control = 4; // attack
  CHECK(packed_ssg(op) == 0x0C);
  op.ssg_type_envelope_control = 7; // attack + alternate + hold
  CHECK(packed_ssg(op) == 0x0F);

  for (int type = 0; type < 8; ++type) {
    op.ssg_type_envelope_control = static_cast<uint8_t>(type);
    CHECK(to_operator_params(op).ssg == 0x08 + type);
  }
}

/// The fields the translation deliberately drops: multiple, detune and the
/// rest do not shape an envelope.
TEST_CASE("only envelope registers count as a change") {
  const ym2612::OperatorSettings a = worked_example();
  ym2612::OperatorSettings b = a;
  b.multiple = 7;
  b.detune = 3;
  b.amplitude_modulation_enable = true;
  CHECK(same_envelope(to_operator_params(a), to_operator_params(b)));

  b = a;
  b.sustain_rate = 6;
  CHECK(!same_envelope(to_operator_params(a), to_operator_params(b)));

  EnvelopeCurveCache cache;
  cache.set_clock(&leaping_clock);
  ym2612::OperatorSettings op = a;
  get(cache, op);
  CHECK(cache.rebuild_count() == 1);
  op.multiple = 4;
  get(cache, op);
  CHECK(cache.rebuild_count() == 1);
  op.decay_rate = 12;
  get(cache, op);
  CHECK(cache.rebuild_count() == 2);
}

// -------------------------------------------------------- reference note

TEST_CASE("a note's envelope is at the pitch it is played at") {
  CHECK(pitch_of(60) == ym2612_eg::NotePitch::from_midi(60));
  CHECK(pitch_of(107) == ym2612_eg::NotePitch::from_midi(107));
  // C8 takes twice the F-number of C7, as the chip has no block for it.
  CHECK(pitch_of(108) == ym2612_eg::NotePitch{1288, 7});
}

TEST_CASE("the reference note is a setting") {
  const auto middle_c = ym2612_eg::NotePitch::from_midi(60);
  CHECK(reference_midi_note() == kDefaultReferenceMidiNote);
  CHECK(reference_pitch().fnum == middle_c.fnum);
  CHECK(reference_pitch().block == middle_c.block);

  set_reference_midi_note(72); // C5
  CHECK(reference_midi_note() == 72);
  CHECK(reference_pitch().block == 5);
  CHECK(reference_pitch().fnum == ym2612_eg::NotePitch::from_midi(72).fnum);

  // The preference is a plain integer on disk, so it is clamped rather than
  // trusted.
  set_reference_midi_note(-1);
  CHECK(reference_midi_note() == kMinReferenceMidiNote);
  set_reference_midi_note(1000);
  CHECK(reference_midi_note() == kMaxReferenceMidiNote);

  set_reference_midi_note(kDefaultReferenceMidiNote);
}

/// The same registers decay far faster high up the keyboard.
TEST_CASE("key scaling follows the reference note") {
  ym2612::OperatorSettings op = worked_example();
  op.key_scale = 3;

  set_reference_midi_note(36); // C2
  const double low = curve_of(op).decay_end_ms;
  set_reference_midi_note(96); // C7
  const double high = curve_of(op).decay_end_ms;
  set_reference_midi_note(kDefaultReferenceMidiNote);

  CHECK(low > 0.0);
  CHECK(high > 0.0);
  CHECK(high < low * 0.5);

  // The same, asked for by the note.
  CHECK(curve_of(op, ym2612_eg::NotePitch::from_midi(36)).decay_end_ms == low);
  CHECK(curve_of(op, ym2612_eg::NotePitch::from_midi(96)).decay_end_ms == high);
}

/// The note is part of what a cached curve was built at, so moving it
/// invalidates every operator's curve.
TEST_CASE("the cache rebuilds when the reference note changes") {
  EnvelopeCurveCache cache;
  cache.set_clock(&leaping_clock);
  ym2612::OperatorSettings op = worked_example();
  op.key_scale = 3;

  get(cache, op);
  get(cache, op);
  CHECK(cache.rebuild_count() == 1);

  set_reference_midi_note(84); // C6
  get(cache, op);
  get(cache, op);
  CHECK(cache.rebuild_count() == 2);

  set_reference_midi_note(kDefaultReferenceMidiNote);
  get(cache, op);
  CHECK(cache.rebuild_count() == 3);
}

/// A voice at the reference note is drawn by the curve already on screen
/// rather than by one of its own.
TEST_CASE("a voice at the reference note reuses the reference curve") {
  ym2612::OperatorSettings op = worked_example();
  op.key_scale = 3; // every block is its own key-scale value

  set_reference_midi_note(kMinReferenceMidiNote); // C0
  const EnvelopeCurve reference = curve_of(op);

  const auto params = to_operator_params(op);
  VoiceCurveCache cache;
  int budget = 1;
  CHECK(cache.get(params, reference_pitch(), reference, reference_pitch(),
                  budget) == &reference);
  CHECK(budget == 1);
  CHECK(cache.rebuild_count() == 0);

  // Any other note is its own entry, simulated on the reference curve's axis.
  const EnvelopeCurve *voice =
      cache.get(params, ym2612_eg::NotePitch::from_midi(96), reference,
                reference_pitch(), budget);
  CHECK(voice != nullptr);
  CHECK(voice != &reference);
  CHECK(budget == 0);
  CHECK(cache.rebuild_count() == 1);
  CHECK(cache.size() == 1);
  CHECK(cache.size() <= VoiceCurveCache::kMaxEntries);

  set_reference_midi_note(kDefaultReferenceMidiNote);
}

} // namespace
