#include "patches/patch_tweak.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <utility>

namespace patch_lab {
namespace {

using ym2612::ChannelInstrument;
using ym2612::OperatorField;
using ym2612::OperatorSettings;

// Below this an attack takes seconds, and at 0 the operator never sounds.
constexpr int kMinAttack = 4;
constexpr int kMaxDecay = 31 + 15 * 2;
constexpr int kMaxShift = 127;
constexpr double kDecibelsPerTotalLevel = 0.75;
constexpr int kSilentTotalLevel = 127;

bool is_carrier(const ChannelInstrument &instrument, std::size_t index) {
  return index >= ym2612::algorithm_modulator_count[instrument.algorithm];
}

/// The first enabled carrier, or modulator, with the lowest `key`.
template <typename Key>
const OperatorSettings *lowest(const ChannelInstrument &instrument,
                               bool carrier, Key key) {
  const OperatorSettings *picked = nullptr;
  for (std::size_t i = 0; i < 4; ++i) {
    const auto &op = instrument.operators[i];
    if (op.enable && is_carrier(instrument, i) == carrier &&
        (picked == nullptr ||
         std::invoke(key, op) < std::invoke(key, *picked))) {
      picked = &op;
    }
  }
  return picked;
}

/// The operator `tweak` is read from; null when no enabled one counts.
const OperatorSettings *heard_operator(const ChannelInstrument &instrument,
                                       Tweak tweak) {
  switch (tweak) {
  case Tweak::Volume:
    return lowest(instrument, true, &OperatorSettings::total_level);
  case Tweak::Brightness:
    return lowest(instrument, false, &OperatorSettings::total_level);
  case Tweak::Attack:
    return lowest(instrument, true,
                  [](const OperatorSettings &op) { return -op.attack_rate; });
  case Tweak::Decay:
    // The one that holds its level longest once its attack is over.
    return lowest(instrument, true, [](const OperatorSettings &op) {
      return std::pair(op.sustain_level, op.decay_rate);
    });
  case Tweak::Release:
    return lowest(instrument, true, &OperatorSettings::release_rate);
  }
  return nullptr;
}

uint8_t moved(int value, int shift, int low, int high) {
  return static_cast<uint8_t>(std::clamp(value + shift, low, high));
}

bool any_carrier_audible(const ChannelInstrument &instrument) {
  const auto *loudest = heard_operator(instrument, Tweak::Volume);
  return loudest != nullptr && loudest->total_level < kSilentTotalLevel;
}

/// Whether Volume moves operator `i`. A silent carrier adds nothing to the
/// mix, so it stays silent -- unless every carrier is, when they all come up.
bool moved_by_volume(const ChannelInstrument &instrument, std::size_t i,
                     bool any_audible) {
  const auto &op = instrument.operators[i];
  return op.enable && is_carrier(instrument, i) &&
         (!any_audible || op.total_level < kSilentTotalLevel);
}

void shift_volume(ChannelInstrument &instrument, int shift) {
  const bool any_audible = any_carrier_audible(instrument);
  // Carriers stay in balance: all of them stop when the first one reaches an
  // end, since the mix between them is part of the sound. One that sounds
  // stops short of silence, so turning the volume down and up again never
  // wakes a carrier that was silent on purpose.
  const int floor = any_audible ? kSilentTotalLevel - 1 : kSilentTotalLevel;
  int quietest = 0;
  int loudest = kSilentTotalLevel;
  for (std::size_t i = 0; i < 4; ++i) {
    if (moved_by_volume(instrument, i, any_audible)) {
      quietest = std::max<int>(quietest, instrument.operators[i].total_level);
      loudest = std::min<int>(loudest, instrument.operators[i].total_level);
    }
  }
  const int amount = std::clamp(shift, std::min(0, quietest - floor), loudest);
  for (std::size_t i = 0; i < 4; ++i) {
    if (moved_by_volume(instrument, i, any_audible)) {
      auto &op = instrument.operators[i];
      op.total_level = static_cast<uint8_t>(op.total_level - amount);
    }
  }
}

void shift_brightness(ChannelInstrument &instrument, int shift) {
  for (std::size_t i = 0; i < 4; ++i) {
    auto &op = instrument.operators[i];
    if (op.enable && !is_carrier(instrument, i)) {
      op.total_level = moved(op.total_level, -shift, 0, 127);
    }
  }
}

void shift_envelopes(ChannelInstrument &instrument, Tweak tweak, int shift) {
  for (auto &op : instrument.operators) {
    if (!op.enable) {
      continue;
    }
    switch (tweak) {
    case Tweak::Attack:
      op.attack_rate = moved(op.attack_rate, shift,
                             std::min<int>(kMinAttack, op.attack_rate), 31);
      break;
    case Tweak::Decay:
      // Two steps of a rate halve its time, as one step of level drops 3 dB.
      op.decay_rate = moved(op.decay_rate, shift, 0, 31);
      op.sustain_level = moved(op.sustain_level, shift / 2, 0, 15);
      break;
    case Tweak::Release:
      // Release runs at twice the rate per step. A sustain rate of 0 means the
      // note holds, which stays true whichever way this moves.
      op.release_rate = moved(op.release_rate, shift, 0, 15);
      if (op.sustain_rate != 0) {
        op.sustain_rate = moved(op.sustain_rate, shift * 2, 1, 31);
      }
      break;
    default:
      break;
    }
  }
}

ChannelInstrument shifted(const ChannelInstrument &base, Tweak tweak,
                          int shift) {
  auto instrument = base;
  switch (tweak) {
  case Tweak::Volume:
    shift_volume(instrument, shift);
    break;
  case Tweak::Brightness:
    shift_brightness(instrument, shift);
    break;
  default:
    shift_envelopes(instrument, tweak, shift);
    break;
  }
  return instrument;
}

} // namespace

std::optional<int> tweak_value(const ChannelInstrument &instrument,
                               Tweak tweak) {
  const auto *op = heard_operator(instrument, tweak);
  if (op == nullptr) {
    return std::nullopt;
  }
  switch (tweak) {
  case Tweak::Volume:
  case Tweak::Brightness:
    return 127 - op->total_level;
  case Tweak::Attack:
    return op->attack_rate;
  case Tweak::Decay:
    return op->decay_rate + op->sustain_level * 2;
  case Tweak::Release:
    return op->release_rate;
  }
  return std::nullopt;
}

TweakRange tweak_range(const ChannelInstrument &instrument, Tweak tweak) {
  switch (tweak) {
  case Tweak::Attack:
    return {std::min(kMinAttack, tweak_value(instrument, tweak).value_or(31)),
            31};
  case Tweak::Decay:
    return {0, kMaxDecay};
  case Tweak::Release:
    return {0, 15};
  default:
    return {0, 127};
  }
}

ChannelInstrument with_tweak(const ChannelInstrument &base, Tweak tweak,
                             int value) {
  if (!tweak_value(base, tweak)) {
    return base;
  }
  auto best = base;
  int best_distance = std::abs(*tweak_value(base, tweak) - value);
  // Nearest shift first: of the shifts that land equally close, the smallest
  // leaves the most of the instrument as it was.
  for (int amount = 1; amount <= kMaxShift && best_distance > 0; ++amount) {
    for (const int shift : {amount, -amount}) {
      auto candidate = shifted(base, tweak, shift);
      const int distance = std::abs(*tweak_value(candidate, tweak) - value);
      if (distance < best_distance) {
        best = candidate;
        best_distance = distance;
      }
    }
  }
  return best;
}

std::array<TweakFields, 4> tweak_fields(const ChannelInstrument &instrument,
                                        Tweak tweak) {
  std::array<TweakFields, 4> fields{};
  if (!tweak_value(instrument, tweak)) {
    return fields;
  }
  const bool any_audible = any_carrier_audible(instrument);
  for (std::size_t i = 0; i < 4; ++i) {
    const auto &op = instrument.operators[i];
    if (!op.enable) {
      continue;
    }
    const auto move = [&](OperatorField field, bool moved = true) {
      fields[i][ym2612::field_index(field)] = moved;
    };
    switch (tweak) {
    case Tweak::Volume:
      move(OperatorField::TotalLevel,
           moved_by_volume(instrument, i, any_audible));
      break;
    case Tweak::Brightness:
      move(OperatorField::TotalLevel, !is_carrier(instrument, i));
      break;
    case Tweak::Attack:
      move(OperatorField::AttackRate);
      break;
    case Tweak::Decay:
      move(OperatorField::DecayRate);
      move(OperatorField::SustainLevel);
      break;
    case Tweak::Release:
      move(OperatorField::ReleaseRate);
      move(OperatorField::SustainRate, op.sustain_rate != 0);
      break;
    }
  }
  return fields;
}

std::optional<TweakShape> tweak_shape(const ChannelInstrument &instrument) {
  const auto *loudest = heard_operator(instrument, Tweak::Volume);
  if (loudest == nullptr) {
    return std::nullopt;
  }
  const auto *fastest = heard_operator(instrument, Tweak::Attack);
  const auto *held = heard_operator(instrument, Tweak::Decay);
  const auto *released = heard_operator(instrument, Tweak::Release);
  const auto fraction = [](int value, int top) {
    return static_cast<float>(value) / static_cast<float>(top);
  };
  TweakShape shape;
  shape.level = 1.0f - fraction(loudest->total_level, kSilentTotalLevel);
  shape.attack = 1.0f - fraction(fastest->attack_rate, 31);
  // A decay rate of 0 never leaves the peak.
  shape.decay =
      held->decay_rate == 0 ? 1.0f : 1.0f - fraction(held->decay_rate, 31);
  shape.sustain =
      held->decay_rate == 0 ? 1.0f : 1.0f - fraction(held->sustain_level, 15);
  shape.hold = fraction(held->sustain_rate, 31);
  shape.release = 1.0f - fraction(released->release_rate, 15);
  return shape;
}

std::string tweak_text(const ChannelInstrument &instrument, Tweak tweak) {
  const auto *op = heard_operator(instrument, tweak);
  if (op == nullptr) {
    return "-";
  }
  switch (tweak) {
  case Tweak::Volume:
    return "Carrier TL " + std::to_string(op->total_level);
  case Tweak::Brightness:
    return "Modulator TL " + std::to_string(op->total_level);
  case Tweak::Attack:
    return "AR " + std::to_string(op->attack_rate);
  case Tweak::Decay:
    return "DR " + std::to_string(op->decay_rate) + "  SL " +
           std::to_string(op->sustain_level);
  case Tweak::Release:
    return "RR " + std::to_string(op->release_rate) + "  SR " +
           std::to_string(op->sustain_rate);
  }
  return {};
}

std::string tweak_change_text(const ChannelInstrument &from,
                              const ChannelInstrument &to, Tweak tweak) {
  const auto before = tweak_value(from, tweak);
  const auto after = tweak_value(to, tweak);
  if (tweak != Tweak::Volume || !before || !after) {
    return tweak_text(to, tweak);
  }
  char text[32];
  std::snprintf(text, sizeof(text), "%+.1f dB",
                (*after - *before) * kDecibelsPerTotalLevel);
  return text;
}

} // namespace patch_lab
