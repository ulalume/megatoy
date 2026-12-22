#include "gui/components/operator_commands.hpp"
#include "app/operator_commands.hpp"
#include <imgui.h>
#include <string>

namespace ui {
namespace {

std::string clipboard_text() {
  const char *text = ImGui::GetClipboardText();
  return text != nullptr ? text : "";
}

} // namespace

void copy_operators(AppContext &ctx, const patches::PatchDocument &document) {
  if (app::copy_operators(ctx, document)) {
    ImGui::SetClipboardText(ctx.state.operator_clipboard.text.c_str());
  }
}

void paste_operators(AppContext &ctx, patches::PatchDocument &document) {
  app::paste_operators(ctx, document, clipboard_text());
}

void operator_command_items(MenuBuilder &menu, AppContext &ctx,
                            patches::PatchDocument &document) {
  const auto &selection = app::operator_edit(ctx, document).selection;
  const bool mac_behavior = ImGui::GetIO().ConfigMacOSXBehaviors;

  if (menu.item(app::copy_operators_label(selection).c_str(),
                mac_behavior ? "Cmd+C" : "Ctrl+C", false, !selection.empty())) {
    copy_operators(ctx, document);
  }
  menu.disabled_hint("Click an operator to select it.");

  const auto paste = app::operator_paste(ctx, document, clipboard_text());
  if (menu.item(paste.label.c_str(), mac_behavior ? "Cmd+V" : "Ctrl+V", false,
                paste.possible())) {
    paste_operators(ctx, document);
  }
  menu.disabled_hint(paste.rows.empty()
                         ? "Copy an operator first."
                         : "Select the operators to paste into.");

  if (menu.item(app::swap_operators_label(selection).c_str(),
                mac_behavior ? "Cmd+Shift+X" : "Ctrl+Shift+X", false,
                app::can_swap_operators(selection))) {
    app::swap_operators(ctx, document);
  }
  menu.disabled_hint("Shift-click to select exactly two operators.");
}

} // namespace ui
