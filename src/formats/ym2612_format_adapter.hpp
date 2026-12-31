#pragma once

#include "ym2612/patch.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <ym2612_format/format.hpp>
#include <ym2612_format/patch.hpp>

/// ym2612::Patch to and from the ym2612_format library's own patch.
namespace formats::adapter {

/// Without the macros.
ym2612_format::Patch to_library(const ym2612::Patch &patch);

/// Every patch in `bytes`, with the names they give them, and `name` for those
/// without. Empty on failure.
std::vector<ym2612::Patch> read(ym2612_format::Format format,
                                const std::vector<std::uint8_t> &bytes,
                                const std::string &name = {});
/// The same of a file, whose own name stands in.
std::vector<ym2612::Patch> read_file(ym2612_format::Format format,
                                     const std::filesystem::path &path);

/// Only a .fui takes the macros, and keeps what `original`, the .fui file that
/// `patch` was read from, holds beyond a patch.
std::optional<std::vector<std::uint8_t>>
serialize(ym2612_format::Format format, const ym2612::Patch &patch,
          const std::vector<std::uint8_t> &original = {});

std::optional<std::string> serialize_text(ym2612_format::Format format,
                                          const ym2612::Patch &patch);

} // namespace formats::adapter
