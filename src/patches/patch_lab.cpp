#include "patch_lab.hpp"
#include "ym2612/operator_edit.hpp"
#include "ym2612/types.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <random>
#include <string_view>

namespace patch_lab {
namespace {

using ym2612::OperatorSettings;

/// A register's values, or those one is drawn from.
struct Range {
  int min;
  int max;

  uint8_t clamp(int value) const {
    return static_cast<uint8_t>(std::clamp(value, min, max));
  }

  uint8_t random(std::mt19937 &rng) const {
    return static_cast<uint8_t>(std::uniform_int_distribution(min, max)(rng));
  }

  /// The more towards one end the greater `exponent` is.
  uint8_t random_biased(std::mt19937 &rng, double exponent,
                        bool towards_min) const {
    const double u = std::uniform_real_distribution(0.0, 1.0)(rng);
    const double sample =
        towards_min ? std::pow(u, exponent) : 1.0 - std::pow(1.0 - u, exponent);
    return static_cast<uint8_t>(std::llround(min + sample * (max - min)));
  }
};

/// Seeded with `seed`, or at random when it is negative; `used` is told with
/// what.
std::mt19937 make_rng(int seed, std::uint32_t &used) {
  used = seed < 0 ? std::random_device{}() : static_cast<std::uint32_t>(seed);
  return std::mt19937{used};
}

bool random_bool(std::mt19937 &rng, double probability = 0.5) {
  return std::bernoulli_distribution(probability)(rng);
}

template <typename T> T lerp_value(T a, T b, float t) {
  const auto from = static_cast<float>(a);
  return static_cast<T>(std::round(from + (static_cast<float>(b) - from) * t));
}

/// What a random operator is drawn from.
struct OperatorRanges {
  Range attack_rate;
  Range decay_rate;
  Range sustain_rate;
  Range release_rate;
  Range sustain_level;
  Range total_level;
  Range multiple;
  Range detune;
};

struct CategoryDefinition {
  std::string_view id;
  std::string_view display_name;
  std::array<uint8_t, 4> algorithms;
  Range feedback;
  Range ams;
  Range pms;
  OperatorRanges modulator;
  OperatorRanges carrier;
};

constexpr Range kAms{0, 3};
constexpr Range kPms{0, 7};
constexpr Range kAlgorithm{0, 7};
constexpr Range kFeedback{0, 7};
constexpr Range kKeyScale{0, 3};
constexpr Range kSsgType{0, 7};

// The operator rows read AR, DR, SR, RR, SL, TL, MUL, DT.
constexpr std::array<CategoryDefinition, 4> kCategories = {{
    {"bass",
     "Low-End Bass",
     {0, 1, 2, 3},
     {4, 7},
     {0, 1},
     {0, 1},
     {{24, 31}, {8, 20}, {8, 20}, {6, 12}, {10, 15}, {40, 96}, {1, 5}, {0, 2}},
     {{18, 28}, {8, 18}, {4, 12}, {3, 8}, {0, 7}, {0, 28}, {0, 3}, {0, 1}}},
    {"pad",
     "Lush Pad",
     {3, 4, 5, 5},
     {1, 4},
     {0, 2},
     {1, 5},
     {{8, 16}, {4, 12}, {2, 8}, {6, 12}, {4, 12}, {30, 70}, {0, 4}, {0, 2}},
     {{3, 10}, {4, 10}, {4, 9}, {4, 10}, {1, 4}, {0, 18}, {0, 5}, {0, 2}}},
    {"bell",
     "Chime & Bell",
     {5, 6, 7, 7},
     {0, 2},
     {0, 1},
     {0, 2},
     {{26, 31}, {10, 20}, {18, 28}, {2, 6}, {0, 4}, {45, 110}, {6, 12}, {2, 6}},
     {{26, 31}, {10, 20}, {18, 28}, {8, 15}, {4, 12}, {0, 12}, {0, 7}, {2, 6}}},
    {"lead",
     "Expressive Lead",
     {0, 2, 3, 4},
     {2, 5},
     {0, 3},
     {0, 6},
     {{18, 30}, {6, 14}, {6, 14}, {6, 12}, {0, 6}, {35, 90}, {0, 6}, {0, 3}},
     {{14, 24}, {6, 12}, {6, 12}, {6, 12}, {2, 8}, {0, 16}, {0, 4}, {0, 3}}},
}};
constexpr OperatorRanges kWildModulator{{0, 31}, {0, 31},   {0, 31}, {0, 15},
                                        {0, 15}, {28, 110}, {0, 15}, {0, 7}};
constexpr OperatorRanges kWildCarrier{{0, 31}, {0, 31}, {0, 31}, {0, 15},
                                      {0, 15}, {0, 32}, {0, 15}, {0, 7}};

struct VariedField {
  uint8_t OperatorSettings::*member;
  Range range;
  /// Steps for each step of the amount asked for.
  int scale = 1;
};

/// In the order a seed's random numbers are drawn for them.
constexpr VariedField kVariedFields[] = {
    {&OperatorSettings::attack_rate, {0, 31}},
    {&OperatorSettings::decay_rate, {0, 31}},
    {&OperatorSettings::sustain_rate, {0, 31}},
    {&OperatorSettings::release_rate, {0, 15}},
    {&OperatorSettings::sustain_level, {0, 15}},
    {&OperatorSettings::total_level, {0, 127}, 4},
    {&OperatorSettings::key_scale, kKeyScale},
    {&OperatorSettings::multiple, {0, 15}},
    {&OperatorSettings::detune, {0, 7}},
};

// The register encoding is sign-magnitude, so interpolating it directly is not
// monotonic in pitch. Rounding is done on the signed offset.
uint8_t blend_detune(uint8_t a, uint8_t b, float t) {
  constexpr int kLinearZero = 3;
  const int signed_a = ym2612::detune_to_linear(a) - kLinearZero;
  const int signed_b = ym2612::detune_to_linear(b) - kLinearZero;
  return ym2612::detune_from_linear(lerp_value(signed_a, signed_b, t) +
                                    kLinearZero);
}

void blend_operator(OperatorSettings &op, const OperatorSettings &other,
                    float t, int operator_index) {
  const auto detune = blend_detune(op.detune, other.detune, t);
  for (const auto &field : kVariedFields) {
    op.*field.member = lerp_value(op.*field.member, other.*field.member, t);
  }
  op.detune = detune;
  if (t >= static_cast<float>(operator_index + 1) / 4.0f) {
    op.ssg_enable = other.ssg_enable;
    op.ssg_type_envelope_control = other.ssg_type_envelope_control;
    op.amplitude_modulation_enable = other.amplitude_modulation_enable;
  }
}

using Sources = std::initializer_list<const ym2612::ChannelInstrument *>;

bool is_carrier(const ym2612::ChannelInstrument &instrument, int index) {
  return index >= ym2612::algorithm_modulator_count[instrument.algorithm];
}

// Limits a carrier's TL to `cap`, or to its higher TL as a carrier in one of
// the sources. A former modulator's TL is therefore brought down, while a
// carrier that was already silenced stays silent.
void limit_carrier_level(ym2612::ChannelInstrument &instrument, int index,
                         int cap, Sources sources) {
  if (!is_carrier(instrument, index)) {
    return;
  }
  int limit = cap;
  for (const auto *source : sources) {
    if (is_carrier(*source, index)) {
      limit = std::max<int>(limit, source->operators[index].total_level);
    }
  }
  auto &op = instrument.operators[index];
  op.total_level = static_cast<uint8_t>(std::min<int>(op.total_level, limit));
}

void vary(uint8_t &value, const Range &range, int amount, std::mt19937 &rng) {
  const int delta =
      amount > 0 ? std::uniform_int_distribution(-amount, amount)(rng) : 0;
  value = range.clamp(value + delta);
}

void mutate_operator(OperatorSettings &op, std::mt19937 &rng,
                     const MutateOptions &options) {
  for (const auto &field : kVariedFields) {
    if (random_bool(rng, options.probability)) {
      vary(op.*field.member, field.range, options.amount * field.scale, rng);
    }
  }

  if (random_bool(rng, options.probability)) {
    op.amplitude_modulation_enable = !op.amplitude_modulation_enable;
  }

  const float ssg_probability =
      options.probability <= 0.0f
          ? 0.0f
          : std::clamp(options.probability * 0.4f, 0.02f, 0.25f);
  if (random_bool(rng, ssg_probability)) {
    if (!op.ssg_enable || !random_bool(rng, 0.6)) {
      op.ssg_enable = !op.ssg_enable;
    }
    if (op.ssg_enable) {
      vary(op.ssg_type_envelope_control, kSsgType, 1, rng);
    }
  }
}

/// All of a random operator but its SSG envelope and its AM switch.
void randomize_operator(OperatorSettings &op, const OperatorRanges &ranges,
                        float level_exponent, bool prefer_loud,
                        std::mt19937 &rng) {
  const auto draw = [&](const Range &range) { return range.random(rng); };
  op.attack_rate = draw(ranges.attack_rate);
  op.decay_rate = draw(ranges.decay_rate);
  op.sustain_rate = draw(ranges.sustain_rate);
  op.release_rate = draw(ranges.release_rate);
  op.sustain_level = draw(ranges.sustain_level);
  op.total_level =
      ranges.total_level.random_biased(rng, level_exponent, prefer_loud);
  op.key_scale = draw(kKeyScale);
  op.multiple = draw(ranges.multiple);
  op.detune = draw(ranges.detune);
}

ym2612::Patch make_template_patch(const CategoryDefinition &definition,
                                  std::mt19937 &rng) {
  ym2612::Patch patch;
  auto &instrument = patch.instrument;
  patch.channel.amplitude_modulation_sensitivity = definition.ams.random(rng);
  patch.channel.frequency_modulation_sensitivity = definition.pms.random(rng);
  std::uniform_int_distribution<size_t> algorithm_index(
      0, definition.algorithms.size() - 1);
  instrument.algorithm = definition.algorithms[algorithm_index(rng)];
  instrument.feedback = definition.feedback.random(rng);

  for (int i = 0; i < 4; ++i) {
    auto &op = instrument.operators[i];
    if (is_carrier(instrument, i)) {
      randomize_operator(op, definition.carrier, 2.6f, true, rng);
    } else {
      randomize_operator(op, definition.modulator, 1.4f, false, rng);
    }
    op.amplitude_modulation_enable = random_bool(rng, 0.25);
  }
  return patch;
}

ym2612::Patch make_wild_patch(std::mt19937 &rng) {
  ym2612::Patch patch;
  auto &instrument = patch.instrument;
  patch.channel.amplitude_modulation_sensitivity = kAms.random(rng);
  patch.channel.frequency_modulation_sensitivity = kPms.random(rng);
  instrument.feedback = kFeedback.random(rng);
  instrument.algorithm = kAlgorithm.random(rng);

  for (int i = 0; i < 4; ++i) {
    auto &op = instrument.operators[i];
    if (is_carrier(instrument, i)) {
      randomize_operator(op, kWildCarrier, 2.8f, true, rng);
    } else {
      randomize_operator(op, kWildModulator, 1.3f, false, rng);
    }
    op.ssg_enable = random_bool(rng, 0.1);
    if (op.ssg_enable) {
      op.ssg_type_envelope_control = kSsgType.random(rng);
    }
    op.amplitude_modulation_enable = random_bool(rng, 0.3);
  }
  return patch;
}

const CategoryDefinition *find_category(std::string_view id) {
  for (const auto &definition : kCategories) {
    if (definition.id == id || definition.display_name == id) {
      return &definition;
    }
  }
  return nullptr;
}

} // namespace

std::vector<CategoryChoice> available_categories() {
  std::vector<CategoryChoice> result;
  for (const auto &category : kCategories) {
    result.push_back(
        {std::string(category.id), std::string(category.display_name)});
  }
  return result;
}

OperationResult merge(const ym2612::Patch &a, const ym2612::Patch &b,
                      const MergeOptions &options) {
  OperationResult result;
  auto rng = make_rng(options.seed, result.seed);
  const auto either = [&]() -> const ym2612::Patch & {
    return random_bool(rng) ? a : b;
  };

  auto &patch = result.patch;
  patch = a;
  patch.name.clear();
  patch.channel.amplitude_modulation_sensitivity =
      either().channel.amplitude_modulation_sensitivity;
  patch.channel.frequency_modulation_sensitivity =
      either().channel.frequency_modulation_sensitivity;
  patch.instrument.feedback = either().instrument.feedback;
  patch.instrument.algorithm = either().instrument.algorithm;

  for (int i = 0; i < 4; ++i) {
    const auto &source = either().instrument;
    patch.instrument.operators[i] = source.operators[i];
    limit_carrier_level(patch.instrument, i, 42, {&source});
  }
  return result;
}

OperationResult random_patch(const RandomOptions &options) {
  OperationResult result;
  auto rng = make_rng(options.seed, result.seed);

  const CategoryDefinition *category = nullptr;
  if (options.mode == RandomOptions::Mode::Category) {
    category = find_category(options.category);
  } else {
    std::uniform_real_distribution<double> dist(0.0, 1.0);
    const double sample = dist(rng);
    if (sample <= 0.50) {
      category = find_category(sample <= 0.25 ? "bell" : "pad");
    }
  }

  if (category) {
    result.patch = make_template_patch(*category, rng);
    MutateOptions mutate_options;
    mutate_options.amount = 3;
    mutate_options.probability = 0.6f;
    mutate_options.allow_algorithm_variation = false;
    std::uniform_int_distribution<int> seed_dist(
        0, std::numeric_limits<int>::max());
    for (int i = 0; i < options.mutate_iterations; ++i) {
      mutate_options.seed = seed_dist(rng);
      mutate_in_place(result.patch, mutate_options);
    }
  } else {
    result.patch = make_wild_patch(rng);
  }

  for (int i = 0; i < 4; ++i) {
    limit_carrier_level(result.patch.instrument, i, 40, {});
  }
  return result;
}

OperationResult morph(const ym2612::Patch &a, const ym2612::Patch &b,
                      const MorphOptions &options) {
  const float mix = std::clamp(options.mix, 0.0f, 1.0f);
  OperationResult result;
  auto &patch = result.patch;
  patch = mix >= 1.0f ? b : a;
  patch.name.clear();
  if (mix <= 0.0f || mix >= 1.0f) {
    return result;
  }

  const auto blend = [mix](uint8_t &value, uint8_t other) {
    value = lerp_value(value, other, mix);
  };
  blend(patch.channel.amplitude_modulation_sensitivity,
        b.channel.amplitude_modulation_sensitivity);
  blend(patch.channel.frequency_modulation_sensitivity,
        b.channel.frequency_modulation_sensitivity);
  blend(patch.instrument.feedback, b.instrument.feedback);
  if (options.interpolate_algorithm) {
    blend(patch.instrument.algorithm, b.instrument.algorithm);
  } else if (mix >= 0.5f) {
    patch.instrument.algorithm = b.instrument.algorithm;
  }

  for (int i = 0; i < 4; ++i) {
    blend_operator(patch.instrument.operators[i], b.instrument.operators[i],
                   mix, i);
    limit_carrier_level(patch.instrument, i, 40,
                        {&a.instrument, &b.instrument});
  }
  return result;
}

MutateResult mutate_in_place(ym2612::Patch &patch,
                             const MutateOptions &options) {
  MutateResult result;
  auto rng = make_rng(options.seed, result.seed);
  const ym2612::ChannelInstrument original = patch.instrument;

  const auto mutate = [&](uint8_t &value, const Range &range, int amount) {
    if (random_bool(rng, options.probability)) {
      vary(value, range, amount, rng);
    }
  };
  mutate(patch.channel.amplitude_modulation_sensitivity, kAms, 1);
  mutate(patch.channel.frequency_modulation_sensitivity, kPms, options.amount);
  if (options.allow_algorithm_variation) {
    mutate(patch.instrument.algorithm, kAlgorithm, 1);
  }
  mutate(patch.instrument.feedback, kFeedback, 1);

  for (int i = 0; i < 4; ++i) {
    mutate_operator(patch.instrument.operators[i], rng, options);
    limit_carrier_level(patch.instrument, i, 42, {&original});
  }
  return result;
}

} // namespace patch_lab
