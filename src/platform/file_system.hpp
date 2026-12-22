#pragma once

#include <filesystem>
#include <vector>

namespace platform {

struct DirectoryEntry {
  std::filesystem::path path;
  bool is_directory = false;
  bool is_regular_file = false;
  /// Reached through a symbolic link; the two above are of what it leads to.
  bool is_symlink = false;
};

/// What the folder holds, in no particular order; empty when it cannot be read
/// to its end.
std::vector<DirectoryEntry> read_directory(const std::filesystem::path &path);

} // namespace platform
