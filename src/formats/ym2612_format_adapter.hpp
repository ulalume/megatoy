#pragma once

#include "ym2612/patch.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <ym2612_format/format.hpp>

/// ym2612::Patch to and from the ym2612_format library's own patch, whose
/// macros megatoy drops.
namespace formats::adapter {

/// Every patch in the file, with the names it gives them. Empty on failure.
std::vector<ym2612::Patch> read_file(ym2612_format::Format format,
                                     const std::filesystem::path &path);

std::optional<std::vector<std::uint8_t>> serialize(ym2612_format::Format format,
                                                   const ym2612::Patch &patch);

std::optional<std::string> serialize_text(ym2612_format::Format format,
                                          const ym2612::Patch &patch);

} // namespace formats::adapter
