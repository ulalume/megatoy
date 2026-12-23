#pragma once

#include "gui/ui_context.hpp"
#include "patches/patch_document.hpp"
#include <string>

struct ImGuiWindow;

namespace ui {

/// The name of the document's editor window, which its tab shows.
std::string document_window_title(UiContext &ctx,
                                  const patches::PatchDocument &document);

/// How a preview document's label is drawn on its tab and title bar, told
/// apart from a document that is kept open. Pushed before Begin(), which
/// records it for the tab, and popped right after.
void push_preview_label_style();
void pop_preview_label_style();

/// Select a window's tab in its dock node, or raise it when it is not
/// docked, without taking the keyboard from another window. False while the
/// node has not built its tabs yet, as on the first frame.
bool bring_window_forward(ImGuiWindow *window);

/// The buttons among the editors' tabs: the open patches at their left, a
/// new one at their right. After the views folded there, which go first.
void render_patch_editor_tab_buttons(UiContext &ctx);

} // namespace ui
