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

// What hash() is made of. The DAC, the LFO, the speakers and each operator's
// enable are how a patch is played rather than the patch (see
// ym2612/playback.hpp).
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
