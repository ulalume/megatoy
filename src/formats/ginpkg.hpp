#pragma once

#include "ym2612/patch.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

/// megatoy's own .ginpkg: a zip with the current patch and those saved before
/// it, each as GIN text.
namespace formats::ginpkg {

struct Version {
  std::string uuid;
  /// Both empty when the history has none.
  std::string timestamp;
  std::string comment;
  /// Nothing when the package lacks it.
  std::optional<std::string> snapshot;
};

struct Package {
  std::string current;
  std::string current_timestamp;
  /// The oldest first.
  std::vector<Version> versions;
};

/// Nothing when the file cannot be read as a package.
std::optional<Package> load_package(const std::filesystem::path &path);

/// Makes `patch` the current one of the package at `path`. The one there
/// before becomes a version; a package that cannot be read is left as it is.
bool save_patch(const std::filesystem::path &path, const ym2612::Patch &patch);

/// The patch in `gin`, a package's current text or a version's snapshot.
std::optional<ym2612::Patch> read_patch(const std::optional<std::string> &gin);

/// The current patch of the package at `path` or, by its uuid, a version.
std::optional<ym2612::Patch> load_patch(const std::filesystem::path &path,
                                        const std::string &uuid = {});

} // namespace formats::ginpkg
