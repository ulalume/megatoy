#pragma once

#include <cstdlib>
#include <memory>
#include <optional>
#include <string>

namespace platform::web {

/// The text JavaScript made with stringToNewUTF8(), freed; none for null.
inline std::optional<std::string> take_js_string(char *text) {
  const std::unique_ptr<char, decltype(&std::free)> owned(text, &std::free);
  return text != nullptr ? std::optional<std::string>(text) : std::nullopt;
}

} // namespace platform::web
