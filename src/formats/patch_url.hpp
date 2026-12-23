#pragma once

#include "ym2612/patch.hpp"
#include <optional>
#include <string>
#include <string_view>

/// A patch as the query of the web version's address.
namespace formats::patch_url {

constexpr int kQueryVersion = 1;

std::string build_query(const ym2612::Patch &patch);

std::optional<ym2612::Patch> parse_query(std::string_view query,
                                         const ym2612::Patch &defaults,
                                         std::string *error = nullptr);

} // namespace formats::patch_url
