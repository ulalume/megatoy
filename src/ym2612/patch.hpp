#pragma once
#include "ym2612/types.hpp"
#include <functional>
#include <nlohmann/json.hpp>
#include <sstream>
#include <string>

namespace ym2612 {

struct Patch {
  std::string name = "";

  GlobalSettings global;
  ChannelSettings channel;
  ChannelInstrument instrument;

  bool operator==(const Patch &) const = default;

  std::string hash() const;
};

/// Whether the chip plays both the same way, whatever they are called.
inline bool same_sound(const Patch &a, const Patch &b) {
  return a.global == b.global && a.channel == b.channel &&
         a.instrument == b.instrument;
}

// GIN as ym2612_format 0.4.0 defines it. The DAC, the LFO, the speakers and
// each operator's enable are how a patch is played rather than the patch (see
// ym2612/playback.hpp), so they are neither written nor read.
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ChannelSettings,
                                   amplitude_modulation_sensitivity,
                                   frequency_modulation_sensitivity)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(OperatorSettings, attack_rate, decay_rate,
                                   sustain_rate, release_rate, sustain_level,
                                   total_level, key_scale, multiple, detune,
                                   ssg_type_envelope_control, ssg_enable,
                                   amplitude_modulation_enable)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(ChannelInstrument, feedback, algorithm,
                                   operators)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(Patch, name, channel, instrument)

inline std::string Patch::hash() const {
  const nlohmann::json data{{"channel", channel}, {"instrument", instrument}};
  std::ostringstream hex;
  hex << std::hex << std::hash<std::string>{}(data.dump());
  return hex.str();
}

} // namespace ym2612
