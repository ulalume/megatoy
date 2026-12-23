#pragma once

#include "app/operator_selection.hpp"
#include "gui/ui_context.hpp"
#include "patches/patch_document.hpp"
#include <cstdint>
#include <string>

namespace ui {

/// The document whose window is being drawn, which need not be the active
/// one. A change begun on it makes it the active one.
struct DrawnDocument {
  UiContext &ctx;
  patches::PatchDocument &document;
  DocumentUi &ui;
  app::OperatorEdit &operators;
};

/// Records a drag on the last item as one undo step, opened as the item is
/// activated and closed as it is let go. Steps in a row with the same
/// `merge_key` are one.
void track_patch_history(const DrawnDocument &drawn, const std::string &label,
                         const std::string &merge_key);

/// A named slider from 0 to `maximum` over one of the patch's registers, its
/// drags recorded as track_patch_history() does.
void register_slider(const DrawnDocument &drawn, const char *slider,
                     uint8_t &value, int maximum, const char *label,
                     const char *merge_key, const char *value_format = "%d");

/// One editor window per open document, docked together as tabs.
void render_patch_editors(UiContext &ctx);

/// The buttons among the editors' tabs: the open patches at their left, a
/// new one at their right. After the views folded there, which go first.
void render_patch_editor_tab_buttons(UiContext &ctx);

/// True while one of the editor windows has the keyboard.
bool patch_editor_has_focus();

} // namespace ui
