#include "platform/web/web_patch_url.hpp"

#include "core/utf8_utils.hpp"
#include "platform/platform_config.hpp"
#include "ym2612/playback.hpp"
#include "ym2612/types.hpp"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#if defined(MEGATOY_PLATFORM_WEB)
#include <emscripten.h>
#include <emscripten/val.h>
#endif

namespace platform::web::patch_url {
namespace {

constexpr uint32_t kBinaryVersion = 1;
constexpr int kBinaryVersionBits = 4;
constexpr int kNameLengthBits = 6;
constexpr std::string_view kAlphabet =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

std::string percent_decode(std::string_view text) {
  std::string result;
  for (size_t i = 0; i < text.size(); ++i) {
    if (text[i] == '%' && i + 2 < text.size()) {
      const char *digits = text.data() + i + 1;
      uint8_t byte = 0;
      if (std::from_chars(digits, digits + 2, byte, 16).ptr == digits + 2) {
        result.push_back(static_cast<char>(byte));
        i += 2;
        continue;
      }
    }
    result.push_back(text[i]);
  }
  return result;
}

std::string base64url_encode(const std::vector<uint8_t> &data) {
  std::string out;
  uint32_t bits = 0;
  int count = 0;
  for (const uint8_t byte : data) {
    bits = (bits << 8) | byte;
    for (count += 8; count >= 6;) {
      count -= 6;
      out.push_back(kAlphabet[(bits >> count) & 0x3F]);
    }
  }
  if (count > 0) {
    out.push_back(kAlphabet[(bits << (6 - count)) & 0x3F]);
  }
  return out;
}

std::optional<std::vector<uint8_t>> base64url_decode(std::string_view text) {
  text = text.substr(0, text.find_last_not_of('=') + 1);
  if (text.size() % 4 == 1) {
    return std::nullopt;
  }
  std::vector<uint8_t> out;
  uint32_t bits = 0;
  int count = 0;
  for (const char c : text) {
    const auto value = kAlphabet.find(c);
    if (value == std::string_view::npos) {
      return std::nullopt;
    }
    bits = (bits << 6) | static_cast<uint32_t>(value);
    count += 6;
    if (count >= 8) {
      count -= 8;
      out.push_back(static_cast<uint8_t>(bits >> count));
    }
  }
  return out;
}

/// Values of a few bits each, the lowest bit first.
struct BitStream {
  std::vector<uint8_t> bytes;
  size_t at = 0;

  void write(uint32_t value, int count) {
    for (int i = 0; i < count; ++i, ++at) {
      if (at % 8 == 0) {
        bytes.push_back(0);
      }
      bytes.back() |= static_cast<uint8_t>(((value >> i) & 1u) << (at % 8));
    }
  }

  template <typename T> bool read(T &out, int count) {
    uint32_t value = 0;
    for (int i = 0; i < count; ++i, ++at) {
      if (at / 8 >= bytes.size()) {
        return false;
      }
      value |= ((bytes[at / 8] >> (at % 8)) & 1u) << i;
    }
    out = static_cast<T>(value);
    return true;
  }
};

/// Calls `field(value, bits)` on what follows the name, in the order it is
/// packed, until one returns false.
template <typename Patch, typename Field>
bool each_field(Patch &patch, Field field) {
  if (!(field(patch.global.dac_enable, 1) &&
        field(patch.global.lfo_enable, 1) &&
        field(patch.global.lfo_frequency, 3) &&
        field(patch.channel.left_speaker, 1) &&
        field(patch.channel.right_speaker, 1) &&
        field(patch.channel.amplitude_modulation_sensitivity, 2) &&
        field(patch.channel.frequency_modulation_sensitivity, 3) &&
        field(patch.instrument.feedback, 3) &&
        field(patch.instrument.algorithm, 3))) {
    return false;
  }
  return std::all_of(
      ym2612::all_operator_indices.begin(), ym2612::all_operator_indices.end(),
      [&](ym2612::OperatorIndex index) {
        auto &op = patch.instrument.operators[static_cast<size_t>(index)];
        return field(op.attack_rate, 5) && field(op.decay_rate, 5) &&
               field(op.sustain_rate, 5) && field(op.release_rate, 4) &&
               field(op.sustain_level, 4) && field(op.total_level, 7) &&
               field(op.key_scale, 2) && field(op.multiple, 4) &&
               field(op.detune, 3) && field(op.ssg_type_envelope_control, 3) &&
               field(op.ssg_enable, 1) &&
               field(op.amplitude_modulation_enable, 1) && field(op.enable, 1);
      });
}

std::vector<uint8_t> pack(const ym2612::Patch &patch) {
  const std::string name = megatoy::utf8::truncate(
      patch.name.empty() ? "patch" : patch.name, (1u << kNameLengthBits) - 1);
  BitStream stream;
  stream.write(kBinaryVersion, kBinaryVersionBits);
  stream.write(static_cast<uint32_t>(name.size()), kNameLengthBits);
  for (const char c : name) {
    stream.write(static_cast<uint8_t>(c), 8);
  }
  each_field(patch, [&](uint32_t value, int bits) {
    stream.write(std::min(value, (1u << bits) - 1), bits);
    return true;
  });
  return std::move(stream.bytes);
}

/// Null, with the reason in `error`, when `data` does not hold a patch.
std::optional<ym2612::Patch> unpack(std::vector<uint8_t> data,
                                    ym2612::Patch patch, std::string &error) {
  BitStream stream{std::move(data)};
  uint32_t version = 0;
  if (!stream.read(version, kBinaryVersionBits)) {
    error = "Patch binary data is too short.";
    return std::nullopt;
  }
  if (version != kBinaryVersion) {
    error = "Unsupported patch binary version.";
    return std::nullopt;
  }
  uint32_t length = 0;
  bool complete = stream.read(length, kNameLengthBits);
  patch.name.assign(length, '\0');
  for (char &c : patch.name) {
    complete = complete && stream.read(c, 8);
  }
  if (!complete || !each_field(patch, [&](auto &value, int bits) {
        return stream.read(value, bits);
      })) {
    error = "Patch binary data is incomplete.";
    return std::nullopt;
  }
  patch.name = megatoy::utf8::trim_incomplete_suffix(patch.name);
  // Their bits stay in the layout, but how a patch is played is not taken
  // from a link (ym2612/playback.hpp).
  ym2612::clear_playback_fields(patch);
  return patch;
}

} // namespace

std::string build_query(const ym2612::Patch &patch) {
  return "?v=" + std::to_string(kQueryVersion) +
         "&p=" + base64url_encode(pack(patch));
}

std::optional<ym2612::Patch> parse_query(std::string_view query,
                                         const ym2612::Patch &defaults,
                                         std::string *error) {
  if (query.starts_with('?')) {
    query.remove_prefix(1);
  }
  std::optional<std::string> payload;
  while (!query.empty()) {
    const auto pair = query.substr(0, query.find('&'));
    query.remove_prefix(std::min(pair.size() + 1, query.size()));
    const auto equals = pair.find('=');
    if (equals != std::string_view::npos &&
        percent_decode(pair.substr(0, equals)) == "p") {
      payload = percent_decode(pair.substr(equals + 1));
    }
  }
  if (!payload) {
    return std::nullopt;
  }

  std::string reason = "Invalid base64url patch payload.";
  std::optional<ym2612::Patch> patch;
  if (auto data = base64url_decode(*payload)) {
    patch = unpack(std::move(*data), defaults, reason);
  }
  if (!patch && error != nullptr) {
    *error = std::move(reason);
  }
  return patch;
}

#if defined(MEGATOY_PLATFORM_WEB)
namespace {
/// The query of the page's address.
std::string &current_query() {
  static std::string query =
      emscripten::val::global("location")["search"].as<std::string>();
  return query;
}
} // namespace

std::optional<ym2612::Patch>
load_patch_from_current_url(const ym2612::Patch &defaults, std::string *error) {
  return parse_query(current_query(), defaults, error);
}

void sync_patch_to_url_if_needed(const ym2612::Patch &patch) {
  std::string query = build_query(patch);
  if (query == current_query()) {
    return;
  }
  // clang-format off
  EM_ASM({
    history.replaceState(null, "",
                         location.pathname + UTF8ToString($0) + location.hash);
  }, query.c_str());
  // clang-format on
  current_query() = std::move(query);
}
#endif

} // namespace platform::web::patch_url
