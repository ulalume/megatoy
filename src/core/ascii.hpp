#pragma once

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace megatoy::ascii {

/// `value` with A-Z lowered, as extensions and search keys are compared.
inline std::string lower(std::string value) {
  std::transform(
      value.begin(), value.end(), value.begin(),
      [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return value;
}

inline bool is_ascii(std::string_view text) {
  return std::all_of(text.begin(), text.end(),
                     [](unsigned char c) { return c < 0x80; });
}

} // namespace megatoy::ascii
