#include "ym2612/operator_edit.hpp"

#include <algorithm>
#include <utility>
#include <ym2612_format/detune.hpp>

namespace ym2612 {

uint8_t detune_to_linear(uint8_t register_detune) {
  return ym2612_format::detune_to_linear(register_detune);
}

uint8_t detune_from_linear(int linear) {
  return ym2612_format::detune_from_linear(linear);
}

int operator_field_maximum(OperatorField field) {
  // Seven steps, -3 to +3: the register's eight hold zero twice.
  return field == OperatorField::Detune ? 6
                                        : operator_field_info(field).maximum;
}

bool operator_field_is_relative(OperatorField field) {
  // The SSG type names a shape; everything else is an amount.
  return field != OperatorField::SsgType;
}

int read_operator_field(const OperatorSettings &op, OperatorField field) {
  const uint8_t value = op.*operator_field_info(field).member;
  return field == OperatorField::Detune ? detune_to_linear(value) : value;
}

void write_operator_field(OperatorSettings &op, OperatorField field,
                          int value) {
  value = std::clamp(value, 0, operator_field_maximum(field));
  op.*operator_field_info(field).member = field == OperatorField::Detune
                                              ? detune_from_linear(value)
                                              : static_cast<uint8_t>(value);
}

void capture_operator_baseline(OperatorEditBaseline &baseline,
                               const ChannelInstrument &instrument,
                               OperatorField field, int primary_slot) {
  baseline.active = true;
  baseline.field = field;
  baseline.primary = primary_slot;
  for (int slot = 0; slot < 4; ++slot) {
    baseline.values[slot] =
        read_operator_field(operator_at(instrument, slot), field);
  }
}

void apply_operator_field_edit(ChannelInstrument &instrument, uint8_t selection,
                               const OperatorEditBaseline &baseline,
                               OperatorField field, int primary_slot, int value,
                               MultiEditMode mode) {
  if (primary_slot < 0 || primary_slot >= 4) {
    return;
  }

  // The operator the user is actually dragging is always written, whatever
  // state the baseline is in.
  write_operator_field(operator_at(instrument, primary_slot), field, value);

  // No drag behind this edit means no starting point to measure against.
  if (!baseline.active || baseline.field != field ||
      baseline.primary != primary_slot) {
    return;
  }

  const bool relative =
      mode == MultiEditMode::Relative && operator_field_is_relative(field);
  const int delta = value - baseline.values[primary_slot];

  for (int slot = 0; slot < 4; ++slot) {
    if (slot == primary_slot || (selection & (1u << slot)) == 0) {
      continue;
    }
    // Each clamps on its own: holding the group back at the first one to
    // reach an end would stop the operator under the cursor following it.
    const int target = relative ? baseline.values[slot] + delta : value;
    write_operator_field(operator_at(instrument, slot), field, target);
  }
}

void apply_operator_flag_edit(ChannelInstrument &instrument, uint8_t selection,
                              bool OperatorSettings::*flag, bool value) {
  for (int slot = 0; slot < 4; ++slot) {
    if ((selection & (1u << slot)) == 0) {
      continue;
    }
    operator_at(instrument, slot).*flag = value;
  }
}

OperatorClipboard copy_operator(const ChannelInstrument &instrument, int slot) {
  OperatorClipboard clipboard;
  clipboard.has_value = true;
  clipboard.op = operator_at(instrument, slot);
  if (slot == 0) {
    clipboard.feedback = instrument.feedback;
  }
  return clipboard;
}

void paste_operator(ChannelInstrument &instrument, int slot,
                    const OperatorClipboard &clipboard) {
  if (!clipboard.has_value) {
    return;
  }

  auto &target = operator_at(instrument, slot);
  const bool was_enabled = target.enable;
  target = clipboard.op;
  target.enable = was_enabled;

  if (slot == 0 && clipboard.feedback) {
    instrument.feedback = *clipboard.feedback;
  }
}

void swap_operators(ChannelInstrument &instrument, int lhs_slot, int rhs_slot) {
  if (lhs_slot == rhs_slot) {
    return;
  }

  auto &lhs = operator_at(instrument, lhs_slot);
  auto &rhs = operator_at(instrument, rhs_slot);
  const bool lhs_enable = lhs.enable;
  const bool rhs_enable = rhs.enable;
  std::swap(lhs, rhs);
  lhs.enable = lhs_enable;
  rhs.enable = rhs_enable;
}

} // namespace ym2612
