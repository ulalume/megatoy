#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <system_error>
#include <vector>

namespace megatoy::files {

/// Whether `path` is `folder` or lies inside it, by name alone.
bool within(const std::filesystem::path &path,
            const std::filesystem::path &folder);

/// Everything in the file at `path`; nothing when it cannot be opened.
std::optional<std::vector<std::uint8_t>>
read_bytes(const std::filesystem::path &path);
/// True once the disk has taken all of `bytes`.
bool write_bytes(const std::filesystem::path &path,
                 const std::vector<std::uint8_t> &bytes);

/// Moves `source` over `destination`, taking the place of a file there.
bool replace(const std::filesystem::path &source,
             const std::filesystem::path &destination, std::error_code &error);

/**
 * Has `write` write the file at a temporary path beside `path`, then moves
 * that over `path`: a write that fails or is interrupted leaves what was at
 * `path` as it was. The temporary is hidden, so a scan of the folder passes
 * it by. True once `path` holds what was written.
 */
bool write_through_temporary(
    const std::filesystem::path &path,
    const std::function<bool(const std::filesystem::path &temporary)> &write);

} // namespace megatoy::files
