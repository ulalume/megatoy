#include "update/version.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace update {
namespace {

/// Numbers sort before names.
using Identifier = std::variant<std::uint64_t, std::string>;
/// The three numbers, whether it is a full release, and the prerelease.
using Version =
    std::tuple<std::vector<std::uint64_t>, bool, std::vector<Identifier>>;

std::vector<std::string_view> split(std::string_view text) {
  std::vector<std::string_view> parts;
  for (auto dot = text.find('.'); dot != text.npos; dot = text.find('.')) {
    parts.push_back(text.substr(0, dot));
    text.remove_prefix(dot + 1);
  }
  parts.push_back(text);
  return parts;
}

std::optional<std::uint64_t> number(std::string_view text) {
  std::uint64_t value = 0;
  const auto [end, error] =
      std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) {
    return std::nullopt;
  }
  return value;
}

/// Takes `mark` and what follows it off `tag`; null when that is malformed.
std::optional<std::vector<Identifier>> take_suffix(std::string_view &tag,
                                                   char mark) {
  std::vector<Identifier> identifiers;
  const auto at = tag.find(mark);
  if (at == tag.npos) {
    return identifiers;
  }
  for (const auto part : split(tag.substr(at + 1))) {
    if (part.empty() || !std::all_of(part.begin(), part.end(), [](char c) {
          return c == '-' || (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
                 (c >= 'a' && c <= 'z');
        })) {
      return std::nullopt;
    }
    if (const auto value = number(part)) {
      identifiers.emplace_back(*value);
    } else {
      identifiers.emplace_back(std::string(part));
    }
  }
  tag = tag.substr(0, at);
  return identifiers;
}

std::optional<Version> parse(std::string_view tag) {
  if (tag.starts_with('v') || tag.starts_with('V')) {
    tag.remove_prefix(1);
  }
  const auto build = take_suffix(tag, '+');
  auto prerelease = take_suffix(tag, '-');
  const auto core = split(tag);
  if (!build || !prerelease || core.size() != 3) {
    return std::nullopt;
  }
  std::vector<std::uint64_t> numbers;
  for (const auto part : core) {
    const auto value = number(part);
    if (!value) {
      return std::nullopt;
    }
    numbers.push_back(*value);
  }
  const bool full = prerelease->empty();
  return Version{std::move(numbers), full, std::move(*prerelease)};
}

} // namespace

std::optional<bool> is_version_newer(std::string_view candidate,
                                     std::string_view current) {
  const auto lhs = parse(candidate);
  const auto rhs = parse(current);
  if (!lhs || !rhs) {
    return std::nullopt;
  }
  return *lhs > *rhs;
}

} // namespace update
