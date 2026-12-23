#include "gui/components/operator_commands.hpp"
#include "app/operator_commands.hpp"
#include "app/services.hpp"
#include <imgui.h>
#include <string>
#include <utility>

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

MenuRows operator_rows(AppContext &ctx,
                       const patches::PatchDocument &document) {
  using patches::PatchDocument;
  const auto selection_of = [](AppContext &app, const PatchDocument &edited) {
    return app::operator_edit(app, edited).selection;
  };
  const auto row = [&ctx, &document](std::string label, const char *keys,
                                     const char *hint, auto possible,
                                     auto act) {
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors;
    return MenuRow{std::move(label),
                   [&ctx, id = document.id(), possible, act] {
                     auto *found = ctx.services.patch_session.find_document(id);
                     if (found != nullptr && possible(ctx, *found)) {
                       act(ctx, *found);
                     }
                   },
                   (mac ? "Cmd+" : "Ctrl+") + std::string(keys),
                   nullptr,
                   hint,
                   possible(ctx, document)};
  };
  const auto selection = selection_of(ctx, document);
  const auto paste = app::operator_paste(ctx, document, clipboard_text());
  return {row(
              app::copy_operators_label(selection), "C",
              "Click an operator to select it.",
              [selection_of](AppContext &app, const PatchDocument &edited) {
                return !selection_of(app, edited).empty();
              },
              copy_operators),
          row(
              paste.label, "V",
              paste.rows.empty() ? "Copy an operator first."
                                 : "Select the operators to paste into.",
              [](AppContext &app, const PatchDocument &edited) {
                return app::operator_paste(app, edited, clipboard_text())
                    .possible();
              },
              paste_operators),
          row(
              app::swap_operators_label(selection), "Shift+X",
              "Shift-click to select exactly two operators.",
              [selection_of](AppContext &app, const PatchDocument &edited) {
                return app::can_swap_operators(selection_of(app, edited));
              },
              app::swap_operators)};
}

} // namespace ui
