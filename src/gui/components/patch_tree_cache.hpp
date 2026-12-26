#pragma once

#include "patches/patch_filter.hpp"
#include "patches/patch_repository.hpp"
#include "patches/patch_tree_flatten.hpp"
#include "patches/patch_tree_navigation.hpp"

#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace ui {

/**
 * The visible rows, rebuilt only when the tree, the filters or the expansion
 * state change. Expansion lives here too, because ImGui's own tree state is
 * unreachable for rows out of view, which are never drawn.
 */
struct PatchTreeCache {
  const std::vector<patches::PatchEntry> *tree = nullptr;
  std::uint64_t repository_revision = 0;
  std::string search_query;
  patches::StarFilter star_filter;
  std::uint64_t built_open_revision = 0;

  /// Bumped on every expand/collapse, so the rows rebuild on the next frame.
  std::uint64_t open_revision = 1;
  std::unordered_set<std::string> open_directories;
  std::vector<patches::TreeRow> rows;
  /// Bumped whenever `rows` is rebuilt.
  std::uint64_t rows_build = 0;
  /// Where each row starts, kept while the rows and the sizes they were laid
  /// out with stay.
  std::vector<float> tops;
  std::uint64_t tops_build = 0;
  float tops_line = 0.0f;
  float tops_gap = 0.0f;

  patches::TreeRevealState reveal_state;

  const std::vector<patches::TreeRow> &
  get(const std::vector<patches::PatchEntry> &source, std::uint64_t revision,
      const std::string &query_lower, patches::StarFilter shown_stars) {
    if (tree != &source || repository_revision != revision ||
        search_query != query_lower || star_filter != shown_stars ||
        built_open_revision != open_revision) {
      tree = &source;
      repository_revision = revision;
      search_query = query_lower;
      star_filter = shown_stars;
      built_open_revision = open_revision;
      // While filtering, the patches that match stand in one list, out of
      // their folders.
      rows =
          query_lower.empty() && !shown_stars.active()
              ? patches::flatten_visible_rows(source, open_directories)
              : patches::matching_patch_rows(source, query_lower, shown_stars);
      ++rows_build;
    }
    return rows;
  }

  void set_open(const std::string &relative_path, bool open) {
    if (open) {
      open_directories.insert(relative_path);
    } else {
      open_directories.erase(relative_path);
    }
    ++open_revision;
  }

  /// Opens at `to` whatever is open at or below `from`, for a folder about to
  /// move there. What stays open at `from` is harmless if it does move.
  void follow(const std::string &from, const std::string &to) {
    const std::string prefix = from + "/";
    std::vector<std::string> followed;
    for (const auto &path : open_directories) {
      if (path == from || path.rfind(prefix, 0) == 0) {
        followed.push_back(to + path.substr(from.size()));
      }
    }
    open_directories.insert(followed.begin(), followed.end());
    ++open_revision;
  }

  /**
   * Opens the directories above the current patch once it has become current.
   * True when the view should be brought to it. While filtering the rows
   * already follow the matches, and what was open is left as it was.
   */
  bool reveal(const std::vector<patches::PatchEntry> &source,
              const std::string &selection, std::uint64_t revision,
              bool filtering) {
    const auto above = patches::reveal_tree_selection(
        reveal_state, source, selection, revision, filtering);
    if (!above) {
      return false;
    }
    for (const auto &directory : *above) {
      set_open(directory, true);
    }
    return true;
  }
};

} // namespace ui
