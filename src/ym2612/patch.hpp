#pragma once
#include "ym2612/types.hpp"
#include <array>
#include <functional>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>
#include <ym2612_format/patch.hpp>

namespace ym2612 {

/// How a Furnace instrument changes while a note sounds. Read and written, but
/// not played.
struct Macros {
  ym2612_format::ChannelMacros channel;
  std::array<ym2612_format::OperatorMacros, 4> operators;

  bool operator==(const Macros &) const = default;
};

struct Patch {
  std::string name = "";

  GlobalSettings global;
  ChannelSettings channel;
  ChannelInstrument instrument;
  Macros macros;

  bool operator==(const Patch &) const = default;

  std::string hash() const;
};

/// Whether both are the same, whatever they are called.
inline bool same_sound(const Patch &a, const Patch &b) {
  return a.global == b.global && a.channel == b.channel &&
         a.instrument == b.instrument && a.macros == b.macros;
}

// What hash() is made of. The DAC, the LFO, the speakers and each operator's
// enable are how a patch is played rather than the patch (see
// ym2612/playback.hpp). Macros are not in it.
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_ONLY_SERIALIZE(
    ChannelSettings, amplitude_modulation_sensitivity,
    frequency_modulation_sensitivity)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_ONLY_SERIALIZE(
    OperatorSettings, attack_rate, decay_rate, sustain_rate, release_rate,
    sustain_level, total_level, key_scale, multiple, detune,
    ssg_type_envelope_control, ssg_enable, amplitude_modulation_enable)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_ONLY_SERIALIZE(ChannelInstrument, feedback,
                                                  algorithm, operators)

inline std::string Patch::hash() const {
  const nlohmann::json data{{"channel", channel}, {"instrument", instrument}};
  std::ostringstream hex;
  hex << std::hex << std::hash<std::string>{}(data.dump());
  return hex.str();
}

} // namespace ym2612
