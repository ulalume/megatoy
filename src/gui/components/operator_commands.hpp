#pragma once

#include "app/context.hpp"
#include "gui/components/menu_builder.hpp"
#include "patches/patch_document.hpp"

namespace ui {

/// Copy and paste of a document's operators by way of ImGui's clipboard.
void copy_operators(AppContext &ctx, const patches::PatchDocument &document);
void paste_operators(AppContext &ctx, patches::PatchDocument &document);

/// Copy, Paste and Swap as rows of `menu`, shared by the Edit menu, the
/// system's menu bar and an operator's context menu.
void operator_command_items(MenuBuilder &menu, AppContext &ctx,
                            patches::PatchDocument &document);

} // namespace ui
