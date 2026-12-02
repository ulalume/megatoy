#pragma once

// Internals of the library, shared between its sources. Not part of the
// public UI surface -- include only from the patch_selector / patch_*_view
// sources.

#include "patch_selector.hpp"
#include "patches/patch_filter.hpp"

#include <array>
#include <imgui.h>
#include <optional>
#include <string>
#include <string_view>

namespace ui::selector_detail {

/// Whether the entry offers Rename and Delete, in its menu and by key.
bool entry_can_rename(const PatchSelectorContext &context,
                      const patches::PatchEntry &entry);
bool entry_can_delete(const PatchSelectorContext &context,
                      const patches::PatchEntry &entry);

/// Right-click menu for the last drawn item.
void entry_context_menu(PatchSelectorContext &context,
                        const patches::PatchEntry &entry,
                        bool allow_remove_folder = false);

/// The icon picker, a popup opened at the pointer for the context's
/// pending_icon_picker.
void render_icon_picker(PatchSelectorContext &context);

/**
 * A button of the library's header, a frame high and square at the cursor,
 * drawn as a tab: rounded, filled as the shown tab while `shown`, lit under
 * the pointer otherwise, with `icon` in its middle in `icon_color`. While
 * `held` it is filled in the selected colour and takes no presses. Returns
 * whether it was pressed.
 */
bool header_button(const char *id, const char *icon, bool shown, bool held,
                   ImU32 icon_color);

/// The search button, a header button that opens the search row below the
/// library's header, held while the row holds a search; Ctrl/Cmd+F opens
/// the row too.
void render_search_button(PatchSelectorContext &context);

/// Whether the search row shows: once opened, until it is left empty.
bool search_row_open(const PatchSelectorContext &context);

/// The search row: its box, taking the keyboard as it opens, and the stars
/// that show the patches rated that many or more.
void render_search_row(PatchSelectorContext &context);

} // namespace ui::selector_detail
