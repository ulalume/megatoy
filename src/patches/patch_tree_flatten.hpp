#pragma once

// Turns the workspace tree into the flat row list the tree view draws. Pure
// data transform -- deliberately free of ImGui so it can be unit tested.

#include "patches/patch_filter.hpp"
#include "patches/patch_repository.hpp"

#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace patches {

struct TreeRow {
  const PatchEntry *entry;
  int depth; ///< 0 = workspace root level.
  bool is_directory;
  bool is_open; ///< Directories only.
};

/// The rows visible with `open_directories` open, in draw order. A directory is
/// listed when a file lies below it, or when it or one below it is empty on
/// disk. The rows point into `tree`.
std::vector<TreeRow>
flatten_visible_rows(const std::vector<patches::PatchEntry> &tree,
                     const std::unordered_set<std::string> &open_directories);

/// The patches that pass both filters, in the tree's order and at depth 1. The
/// query can match a patch or a directory above it. The rows point into `tree`.
std::vector<TreeRow>
matching_patch_rows(const std::vector<patches::PatchEntry> &tree,
                    const std::string &query_lower, StarFilter shown_stars);

/**
 * The directories the entry at `relative_path` is listed under, outermost
 * first. Empty optional when no entry has that path.
 */
std::optional<std::vector<std::string>>
directories_above(const std::vector<patches::PatchEntry> &tree,
                  const std::string &relative_path);

} // namespace patches
