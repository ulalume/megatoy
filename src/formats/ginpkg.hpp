#pragma once

#include "ym2612/patch.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <ym2612_format/ginpkg.hpp>

/// .ginpkg: the current patch and those saved before it, each as GIN text.
namespace formats::ginpkg {

using Package = ym2612_format::Ginpkg;

/// Nothing when the file cannot be read as a package.
std::optional<Package> load_package(const std::filesystem::path &path);

/// Makes `patch` the current one of the package at `path`. The one there
/// before becomes a version; a package that cannot be read is left as it is.
bool save_patch(const std::filesystem::path &path, const ym2612::Patch &patch);

/// The patch in `gin`, a package's current text or a version's.
std::optional<ym2612::Patch> read_patch(const std::string &gin);

/// The current patch of the package at `path` or, by its uuid, a version.
std::optional<ym2612::Patch> load_patch(const std::filesystem::path &path,
                                        const std::string &uuid = {});

} // namespace formats::ginpkg
