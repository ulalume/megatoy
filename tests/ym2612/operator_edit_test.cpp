#include "support/test.hpp"
#include "ym2612/operator_edit.hpp"
#include "ym2612/patch.hpp" // ChannelInstrument comparison

namespace {

using ym2612::MultiEditMode;
using ym2612::OperatorEditBaseline;
using ym2612::OperatorField;

constexpr uint8_t slots(std::initializer_list<int> list) {
  uint8_t mask = 0;
  for (int slot : list) {
    mask = static_cast<uint8_t>(mask | (1u << slot));
  }
  return mask;
}

ym2612::ChannelInstrument make_instrument() {
  ym2612::ChannelInstrument instrument;
  for (int slot = 0; slot < 4; ++slot) {
    auto &op = ym2612::operator_at(instrument, slot);
    op.total_level = static_cast<uint8_t>(10 * (slot + 1));
    op.attack_rate = static_cast<uint8_t>(slot + 1);
    op.multiple = static_cast<uint8_t>(slot);
    op.detune = 3; // linear 6, i.e. +3
    op.ssg_type_envelope_control = static_cast<uint8_t>(slot);
    op.enable = true;
  }
  return instrument;
}

int total_level(const ym2612::ChannelInstrument &instrument, int slot) {
  return ym2612::operator_at(instrument, slot).total_level;
}

// Editing OP1 writes register 0 and editing OP2 writes register 2. Getting
// this backwards is the whole reason slots exist.
TEST_CASE("slot access follows the display order") {
  ym2612::ChannelInstrument instrument;
  ym2612::operator_at(instrument, 1).total_level = 42;
  CHECK(instrument.operators[2].total_level == 42);
  CHECK(instrument.operators[1].total_level == 0);
}

TEST_CASE("detune reads and writes the linear value") {
  ym2612::OperatorSettings op;
  op.detune = 7; // register for -3
  CHECK(ym2612::read_operator_field(op, OperatorField::Detune) == 0);

  ym2612::write_operator_field(op, OperatorField::Detune, 6); // +3
  CHECK(op.detune == 3);
  CHECK(ym2612::read_operator_field(op, OperatorField::Detune) == 6);
}

TEST_CASE("writes clamp to the field range") {
  ym2612::OperatorSettings op;
  ym2612::write_operator_field(op, OperatorField::TotalLevel, 500);
  CHECK(op.total_level == 127);
  ym2612::write_operator_field(op, OperatorField::TotalLevel, -20);
  CHECK(op.total_level == 0);
  ym2612::write_operator_field(op, OperatorField::KeyScale, 9);
  CHECK(op.key_scale == 3);
}

TEST_CASE("a relative edit moves the whole selection by the delta") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);

  // OP1 10 -> 20 carries OP2 20 -> 30.
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 0, 20,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 20);
  CHECK(total_level(instrument, 1) == 30);
  // Unselected operators do not move.
  CHECK(total_level(instrument, 2) == 30);
  CHECK(total_level(instrument, 3) == 40);
}

TEST_CASE("an absolute edit lands every selected operator on one value") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);

  ym2612::apply_operator_field_edit(instrument, slots({0, 1, 3}), baseline,
                                    OperatorField::TotalLevel, 0, 55,
                                    MultiEditMode::Absolute);
  CHECK(total_level(instrument, 0) == 55);
  CHECK(total_level(instrument, 1) == 55);
  CHECK(total_level(instrument, 3) == 55);
  CHECK(total_level(instrument, 2) == 30);
}

// The reason edits anchor to a baseline instead of accumulating: drag an
// operator into its ceiling, drag back, and it has to return to where it
// started rather than following the clamped one down.
TEST_CASE("a clamped operator returns to its starting value") {
  ym2612::ChannelInstrument instrument;
  ym2612::operator_at(instrument, 0).total_level = 120;
  ym2612::operator_at(instrument, 1).total_level = 125;

  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);

  const uint8_t selection = slots({0, 1});
  // Push past the ceiling: OP2 clamps at 127.
  ym2612::apply_operator_field_edit(instrument, selection, baseline,
                                    OperatorField::TotalLevel, 0, 127,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 127);
  CHECK(total_level(instrument, 1) == 127);

  // Same drag, back to where it began.
  ym2612::apply_operator_field_edit(instrument, selection, baseline,
                                    OperatorField::TotalLevel, 0, 120,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 120);
  CHECK(total_level(instrument, 1) == 125);
}

TEST_CASE("operators clamp independently") {
  ym2612::ChannelInstrument instrument;
  ym2612::operator_at(instrument, 0).total_level = 100;
  ym2612::operator_at(instrument, 1).total_level = 126;

  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 0, 110,
                                    MultiEditMode::Relative);

  // OP2 stopping at its ceiling does not hold OP1 back.
  CHECK(total_level(instrument, 0) == 110);
  CHECK(total_level(instrument, 1) == 127);
}

// A relative detune edit has to add its delta to the linear value; adding it
// to the sign-magnitude register value would jump the pitch around.
TEST_CASE("relative detune moves in linear space") {
  ym2612::ChannelInstrument instrument;
  ym2612::operator_at(instrument, 0).detune = 5; // linear 2, i.e. -1
  ym2612::operator_at(instrument, 1).detune = 0; // linear 3, i.e. 0

  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument, OperatorField::Detune,
                                    0);
  // -1 -> +1 is a delta of two linear steps, so 0 becomes +2.
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::Detune, 0, 4,
                                    MultiEditMode::Relative);
  CHECK(ym2612::operator_at(instrument, 0).detune == 1); // +1
  CHECK(ym2612::operator_at(instrument, 1).detune == 2); // +2
}

// The SSG envelope type names a shape, not an amount, so it is copied
// verbatim even when the editor is in relative mode.
TEST_CASE("the ssg type is always absolute") {
  auto instrument = make_instrument();
  CHECK(!ym2612::operator_field_is_relative(OperatorField::SsgType));

  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument, OperatorField::SsgType,
                                    0);
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::SsgType, 0, 6,
                                    MultiEditMode::Relative);
  CHECK(ym2612::operator_at(instrument, 0).ssg_type_envelope_control == 6);
  CHECK(ym2612::operator_at(instrument, 1).ssg_type_envelope_control == 6);
}

TEST_CASE("a disabled operator still follows the edit") {
  auto instrument = make_instrument();
  ym2612::operator_at(instrument, 1).enable = false;

  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 0, 15,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 1) == 25);
  CHECK(!ym2612::operator_at(instrument, 1).enable);
}

TEST_CASE("an edit without a baseline writes only the primary") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline; // never captured, so active stays false

  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 0, 99,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 99);
  CHECK(total_level(instrument, 1) == 20);
}

// A drag that has ended, or an edit that never had one, still has to write
// the operator under the cursor -- it just has nothing to spread.
TEST_CASE("an edit with no baseline still writes a non zero slot") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;

  ym2612::apply_operator_field_edit(instrument, slots({1, 2}), baseline,
                                    OperatorField::TotalLevel, 2, 77,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 2) == 77);
  CHECK(total_level(instrument, 1) == 20);
}

TEST_CASE("a baseline belonging to another operator does not spread") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::TotalLevel, 0);

  // The drag was started on OP1; this edit is on OP2.
  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 1, 77,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 1) == 77);
  CHECK(total_level(instrument, 0) == 10);
}

TEST_CASE("an out of range slot is ignored") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;
  ym2612::apply_operator_field_edit(instrument, slots({0}), baseline,
                                    OperatorField::TotalLevel, -1, 77,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 10);
}

TEST_CASE("a stale baseline for another field writes only the primary") {
  auto instrument = make_instrument();
  OperatorEditBaseline baseline;
  ym2612::capture_operator_baseline(baseline, instrument,
                                    OperatorField::AttackRate, 0);

  ym2612::apply_operator_field_edit(instrument, slots({0, 1}), baseline,
                                    OperatorField::TotalLevel, 0, 99,
                                    MultiEditMode::Relative);
  CHECK(total_level(instrument, 0) == 99);
  CHECK(total_level(instrument, 1) == 20);
}

TEST_CASE("flags spread absolutely") {
  auto instrument = make_instrument();
  ym2612::apply_operator_flag_edit(instrument, slots({0, 2}),
                                   &ym2612::OperatorSettings::ssg_enable, true);
  CHECK(ym2612::operator_at(instrument, 0).ssg_enable);
  CHECK(ym2612::operator_at(instrument, 2).ssg_enable);
  CHECK(!ym2612::operator_at(instrument, 1).ssg_enable);
  CHECK(!ym2612::operator_at(instrument, 3).ssg_enable);
}

TEST_CASE("copying op1 carries the feedback") {
  auto instrument = make_instrument();
  instrument.feedback = 5;

  const auto from_op1 = ym2612::copy_operator(instrument, 0);
  CHECK(from_op1.has_value);
  CHECK(from_op1.feedback.has_value());
  CHECK(*from_op1.feedback == 5);

  const auto from_op2 = ym2612::copy_operator(instrument, 1);
  CHECK(from_op2.has_value);
  CHECK(!from_op2.feedback.has_value());
}

TEST_CASE("paste overwrites the settings but not the enable flag") {
  auto instrument = make_instrument();
  const auto clipboard = ym2612::copy_operator(instrument, 0);
  ym2612::operator_at(instrument, 1).enable = false;

  ym2612::paste_operator(instrument, 1, clipboard);
  CHECK(total_level(instrument, 1) == 10);
  CHECK(ym2612::operator_at(instrument, 1).attack_rate == 1);
  // Muting an operator to listen to another one survives the paste.
  CHECK(!ym2612::operator_at(instrument, 1).enable);
}

TEST_CASE("pasting op1 elsewhere leaves the feedback alone") {
  auto instrument = make_instrument();
  instrument.feedback = 6;
  const auto clipboard = ym2612::copy_operator(instrument, 0);
  instrument.feedback = 2;

  ym2612::paste_operator(instrument, 2, clipboard);
  CHECK(instrument.feedback == 2);

  ym2612::paste_operator(instrument, 0, clipboard);
  CHECK(instrument.feedback == 6);
}

TEST_CASE("pasting a non op1 copy onto op1 keeps op1s feedback") {
  auto instrument = make_instrument();
  instrument.feedback = 4;
  const auto clipboard = ym2612::copy_operator(instrument, 1);

  ym2612::paste_operator(instrument, 0, clipboard);
  CHECK(instrument.feedback == 4);
  CHECK(total_level(instrument, 0) == 20);
}

TEST_CASE("pasting an empty clipboard changes nothing") {
  auto instrument = make_instrument();
  ym2612::paste_operator(instrument, 1, ym2612::OperatorClipboard{});
  CHECK(total_level(instrument, 1) == 20);
}

TEST_CASE("swap exchanges settings but leaves the enable flags") {
  auto instrument = make_instrument();
  // Three operators muted to audition OP4 on its own: the swap must not
  // undo that.
  ym2612::operator_at(instrument, 0).enable = false;
  ym2612::operator_at(instrument, 3).enable = true;

  ym2612::swap_operators(instrument, 0, 3);
  CHECK(total_level(instrument, 0) == 40);
  CHECK(total_level(instrument, 3) == 10);
  CHECK(!ym2612::operator_at(instrument, 0).enable);
  CHECK(ym2612::operator_at(instrument, 3).enable);
}

TEST_CASE("swap does not move the feedback") {
  auto instrument = make_instrument();
  instrument.feedback = 7;
  ym2612::swap_operators(instrument, 0, 1);
  CHECK(instrument.feedback == 7);
}

TEST_CASE("swapping an operator with itself changes nothing") {
  auto instrument = make_instrument();
  ym2612::swap_operators(instrument, 2, 2);
  CHECK(total_level(instrument, 2) == 30);
}

TEST_CASE("swap round trips") {
  const auto original = make_instrument();
  auto instrument = original;
  ym2612::swap_operators(instrument, 1, 2);
  ym2612::swap_operators(instrument, 1, 2);
  CHECK(instrument == original);
}

} // namespace

