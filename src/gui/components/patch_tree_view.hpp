#pragma once

// The library's folder-hierarchy view. Internal to the selector.

#include "patches/patch_filter.hpp"
#include "patches/patch_repository.hpp"

#include <optional>
#include <string>

struct AppContext;
namespace ui {
struct UiContext;
}

namespace ui::selector_detail {

/// How far each top folder's heading stands below the header or the rows
/// above it, before the interface's scale.
inline constexpr float kHeadingGap = 2.0f;

/**
 * Render the workspace tree, filtered by search text and ratings.
 * Returns true if anything was drawn, so the caller can show an empty-result
 * notice.
 */
bool render_patch_tree(UiContext &ctx, const std::string &query_lower,
                       patches::StarFilter shown_stars);

/// The entry at `relative_path` in the tree as it is now, copied: a change to
/// the files rebuilds the tree.
std::optional<patches::PatchEntry>
listed_entry(const AppContext &ctx, const std::string &relative_path);

} // namespace ui::selector_detail
