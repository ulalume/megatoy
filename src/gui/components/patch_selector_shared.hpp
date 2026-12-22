#pragma once

// Internals of the library, shared between its sources. Not part of the
// public UI surface -- include only from the patch_selector / patch_*_view
// sources.

#include "patches/patch_filter.hpp"
#include "patches/patch_repository.hpp"

struct AppContext;

namespace ui {
struct UiContext;
}

namespace ui::selector_detail {

/// Whether the entry can be renamed, or moved to another folder.
bool entry_can_rename(const AppContext &ctx, const patches::PatchEntry &entry);

/// Right-click menu for the last drawn item.
void entry_context_menu(UiContext &ctx, const patches::PatchEntry &entry,
                        bool allow_remove_folder = false);

/// The icon picker, a popup opened at the pointer by an entry's menu.
void render_icon_picker(UiContext &ctx);

/// The search button, a header button that opens the search row below the
/// library's header, held while the row holds a search; Ctrl/Cmd+F opens
/// the row too.
void render_search_button();

/// Whether the search row shows: once opened, until it is left empty.
bool search_row_open();

/// The search row: its box, taking the keyboard as it opens, and the stars
/// that show the patches rated that many or more.
void render_search_row();

/// What the search row looks for.
patches::SearchQuery library_search();

} // namespace ui::selector_detail
