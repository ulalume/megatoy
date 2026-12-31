#include "formats/ym2612_format_adapter.hpp"
#include "core/files.hpp"
#include "core/utf8_utils.hpp"
#include "platform/system_text.hpp"

#include <cstddef>
#include <ym2612_format/converter.hpp>
#include <ym2612_format/patch.hpp>

namespace formats::adapter {
namespace {

/// Patch files do not tell the encoding of their names. What is not UTF-8 is
/// taken as Shift JIS.
std::string utf8_name(const std::string &name) {
  auto valid = megatoy::utf8::replace_invalid(name);
  return valid == name ? valid : platform::from_shift_jis(name).value_or(valid);
}

ym2612::Patch from_library(const ym2612_format::Patch &patch) {
  ym2612::Patch out;
  out.name = utf8_name(patch.name);

  // Left out: the DAC, the LFO, the speakers and each operator's enable are
  // how a patch is played, not the patch (ym2612/playback.hpp).
  out.channel.amplitude_modulation_sensitivity = patch.ams;
  out.channel.frequency_modulation_sensitivity = patch.fms;

  out.instrument.algorithm = patch.algorithm;
  out.instrument.feedback = patch.feedback;

  for (std::size_t i = 0; i < 4; ++i) {
    const auto &source = patch.operators[i];
    auto &target = out.instrument.operators[i];
    target.attack_rate = source.ar;
    target.decay_rate = source.dr;
    target.sustain_rate = source.sr;
    target.release_rate = source.rr;
    target.sustain_level = source.sl;
    target.total_level = source.tl;
    target.key_scale = source.ks;
    target.multiple = source.ml;
    target.detune = source.dt;
    target.ssg_type_envelope_control = source.ssg;
    target.ssg_enable = source.ssg_enable;
    target.amplitude_modulation_enable = source.am;
  }

  out.macros = {patch.macros, patch.operator_macros};
  return out;
}

} // namespace

ym2612_format::Patch to_library(const ym2612::Patch &patch) {
  ym2612_format::Patch out;
  out.name = patch.name;

  out.dac_enable = patch.global.dac_enable;
  out.lfo_enable = patch.global.lfo_enable;
  out.lfo_frequency = patch.global.lfo_frequency;

  out.left = patch.channel.left_speaker;
  out.right = patch.channel.right_speaker;
  out.ams = patch.channel.amplitude_modulation_sensitivity;
  out.fms = patch.channel.frequency_modulation_sensitivity;

  out.algorithm = patch.instrument.algorithm;
  out.feedback = patch.instrument.feedback;

  for (std::size_t i = 0; i < 4; ++i) {
    const auto &source = patch.instrument.operators[i];
    auto &target = out.operators[i];
    target.ar = source.attack_rate;
    target.dr = source.decay_rate;
    target.sr = source.sustain_rate;
    target.rr = source.release_rate;
    target.sl = source.sustain_level;
    target.tl = source.total_level;
    target.ks = source.key_scale;
    target.ml = source.multiple;
    target.dt = source.detune;
    target.ssg = source.ssg_type_envelope_control;
    target.ssg_enable = source.ssg_enable;
    target.am = source.amplitude_modulation_enable;
    target.enable = source.enable;
  }

  return out;
}

std::vector<ym2612::Patch> read(ym2612_format::Format format,
                                const std::vector<std::uint8_t> &bytes,
                                const std::string &name) {
  auto result =
      ym2612_format::parse_as(format, bytes.data(), bytes.size(), name);
  if (!ym2612_format::is_ok(result)) {
    return {};
  }

  const auto &ok = ym2612_format::get_ok(result);
  std::vector<ym2612::Patch> patches;
  patches.reserve(ok.patches.size());
  for (const auto &patch : ok.patches) {
    patches.push_back(from_library(patch));
  }
  return patches;
}

std::vector<ym2612::Patch> read_file(ym2612_format::Format format,
                                     const std::filesystem::path &path) {
  const auto bytes = megatoy::files::read_bytes(path);
  return bytes ? read(format, *bytes, path.stem().string())
               : std::vector<ym2612::Patch>{};
}

std::optional<std::vector<std::uint8_t>>
serialize(ym2612_format::Format format, const ym2612::Patch &patch,
          const std::vector<std::uint8_t> &original) {
  auto source = to_library(patch);
  if (format == ym2612_format::Format::Fui) {
    source.macros = patch.macros.channel;
    source.operator_macros = patch.macros.operators;
  }
  auto result = ym2612_format::serialize_over(format, source, original.data(),
                                              original.size());
  if (!ym2612_format::is_ok(result)) {
    return std::nullopt;
  }
  return ym2612_format::get_ok(result);
}

std::optional<std::string> serialize_text(ym2612_format::Format format,
                                          const ym2612::Patch &patch) {
  auto result = ym2612_format::serialize_text(format, to_library(patch));
  if (!ym2612_format::is_ok(result)) {
    return std::nullopt;
  }
  return ym2612_format::get_ok(result);
}

} // namespace formats::adapter
