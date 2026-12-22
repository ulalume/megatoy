#include "ym2612/operator_text.hpp"
#include "ym2612/operator_edit.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <optional>
#include <sstream>

namespace ym2612 {
namespace {

/// The columns before the SSG one.
constexpr OperatorField kFields[] = {
    OperatorField::AttackRate,   OperatorField::DecayRate,
    OperatorField::SustainRate,  OperatorField::ReleaseRate,
    OperatorField::SustainLevel, OperatorField::TotalLevel,
    OperatorField::KeyScale,     OperatorField::Multiple,
    OperatorField::Detune,
};
constexpr std::size_t kColumns = std::size(kFields) + 1;

/// The ten values of `line`, or nothing when it is not an operator row.
std::optional<std::vector<long>> parse_row(std::string_view line) {
  constexpr std::string_view separators = " \t,\r";
  line = line.substr(0, line.find(';'));

  std::vector<long> values;
  for (auto at = line.find_first_not_of(separators); at != line.npos;
       at = line.find_first_not_of(separators, at)) {
    const std::string token(
        line.substr(at, line.find_first_of(separators, at) - at));
    at += token.size();
    char *end = nullptr;
    errno = 0;
    values.push_back(std::strtol(token.c_str(), &end, 10));
    if (end == token.c_str() || *end != '\0' || errno != 0) {
      return std::nullopt;
    }
  }
  return values.size() == kColumns ? std::optional(values) : std::nullopt;
}

} // namespace

std::string format_operator_line(const OperatorSettings &op, int display_slot) {
  const int ssg = (op.ssg_type_envelope_control & 0x07) +
                  (op.ssg_enable ? 8 : 0) +
                  (op.amplitude_modulation_enable ? 100 : 0);
  char buf[128];
  std::snprintf(buf, sizeof(buf),
                "   %2d %3d %3d %3d %3d %3d %3d %3d %3d %3d ; OP%d\n",
                op.attack_rate, op.decay_rate, op.sustain_rate, op.release_rate,
                op.sustain_level, op.total_level, op.key_scale, op.multiple,
                op.detune, ssg, display_slot + 1);
  return buf;
}

std::string format_operator_lines(const ChannelInstrument &instrument,
                                  const std::vector<int> &display_slots) {
  std::string out;
  for (int slot : display_slots) {
    out += format_operator_line(operator_at(instrument, slot), slot);
  }
  return out;
}

std::vector<OperatorSettings> parse_operator_lines(std::string_view text) {
  std::vector<OperatorSettings> operators;
  std::istringstream lines{std::string(text)};
  for (std::string line; std::getline(lines, line);) {
    const auto row = parse_row(line);
    if (!row) {
      continue;
    }
    OperatorSettings &op = operators.emplace_back();
    for (std::size_t i = 0; i < std::size(kFields); ++i) {
      const auto &info = operator_field_info(kFields[i]);
      op.*info.member =
          static_cast<uint8_t>(std::clamp<long>((*row)[i], 0, info.maximum));
    }
    long ssg = row->back();
    op.amplitude_modulation_enable = ssg >= 100;
    if (op.amplitude_modulation_enable) {
      ssg -= 100;
    }
    op.ssg_enable = (ssg & 0b1000) != 0;
    op.ssg_type_envelope_control = static_cast<uint8_t>(ssg & 0b0111);
  }
  return operators;
}

std::vector<OperatorPasteTarget>
operator_paste_targets(std::size_t row_count,
                       const std::vector<int> &selected_slots) {
  std::vector<OperatorPasteTarget> targets;
  if (row_count == 0) {
    return targets;
  }
  if (row_count == 1) {
    for (int slot : selected_slots) {
      targets.push_back({slot, 0});
    }
    return targets;
  }
  if (row_count == 4 && selected_slots.size() <= 1) {
    for (int slot = 0; slot < 4; ++slot) {
      targets.push_back({slot, static_cast<std::size_t>(slot)});
    }
    return targets;
  }
  const std::size_t count = std::min(row_count, selected_slots.size());
  for (std::size_t i = 0; i < count; ++i) {
    targets.push_back({selected_slots[i], i});
  }
  return targets;
}

} // namespace ym2612
