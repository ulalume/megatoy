#include "gui/components/operator_commands.hpp"
#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "gui/components/patch_editor.hpp"
#include "ym2612/operator_text.hpp"
#include <imgui.h>
#include <string>
#include <vector>

namespace ui {
namespace {

/// Makes `change` one undo step named `label`.
template <class Change>
void as_step(OperatorCommandContext &context, const std::string &label,
             Change change) {
  if (context.begin_history) {
    context.begin_history(label);
  }
  change();
  if (context.commit_history) {
    context.commit_history();
  }
}

std::string joined(const app::OperatorSelection &selection) {
  return app::operator_selection_label(selection);
}

std::string joined(const std::vector<ym2612::OperatorPasteTarget> &targets) {
  std::string label;
  for (const auto &target : targets) {
    if (!label.empty()) {
      label += ", ";
    }
    label += app::operator_slot_label(target.slot);
  }
  return label;
}

/// What a paste would do: rows from the system clipboard's text, or none.
struct TextPaste {
  std::vector<ym2612::OperatorSettings> rows;
  std::vector<ym2612::OperatorPasteTarget> targets;
  /// The text is the editor's own copy of a single operator, which the
  /// internal clipboard holds with its feedback.
  bool own_single = false;
};

TextPaste read_text_paste(const OperatorEditState &state,
                          const ym2612::OperatorClipboard &clipboard) {
  TextPaste paste;
  const char *text = ImGui::GetClipboardText();
  if (text == nullptr) {
    return paste;
  }
  paste.rows = ym2612::parse_operator_lines(text);
  paste.targets =
      ym2612::operator_paste_targets(paste.rows.size(), state.selection.slots());
  paste.own_single = clipboard.has_value && paste.rows.size() == 1 &&
                     clipboard.text == text;
  return paste;
}

bool uses_text(const TextPaste &paste) {
  return !paste.rows.empty() && !paste.own_single;
}

bool can_paste(const OperatorEditState &state,
               const ym2612::OperatorClipboard &clipboard,
               const TextPaste &paste) {
  if (uses_text(paste)) {
    return !paste.targets.empty();
  }
  return clipboard.has_value && !state.selection.empty();
}

std::string paste_label(const OperatorEditState &state,
                        const TextPaste &paste) {
  if (uses_text(paste) && !paste.targets.empty()) {
    return "Paste to " + joined(paste.targets);
  }
  return paste_operator_label(state);
}

} // namespace

OperatorCommandContext operator_commands(const DrawnDocument &drawn) {
  auto &ctx = drawn.ctx;
  return {drawn.document.patch().instrument, drawn.ui.operator_edit,
          ctx.state.operator_clipboard,
          [&ctx, id = drawn.document.id()](const std::string &label) {
            // Empty merge key: two pastes in a row stay two undo steps.
            app::begin_change(ctx, id, label, {});
          },
          [&ctx]() { app::commit_change(ctx); }};
}

bool can_copy_operator(const OperatorEditState &state) {
  return state.selection.primary >= 0;
}

bool can_paste_operator(const OperatorEditState &state,
                        const ym2612::OperatorClipboard &clipboard) {
  return can_paste(state, clipboard, read_text_paste(state, clipboard));
}

bool can_swap_operators(const OperatorEditState &state) {
  return state.selection.count() == 2;
}

std::string copy_operator_label(const OperatorEditState &state) {
  if (state.selection.primary < 0) {
    return "Copy Operator";
  }
  return "Copy " + joined(state.selection);
}

std::string paste_operator_label(const OperatorEditState &state) {
  if (state.selection.empty()) {
    return "Paste Operator";
  }
  return "Paste to " + joined(state.selection);
}

std::string swap_operators_label(const OperatorEditState &state) {
  if (state.selection.count() != 2) {
    return "Swap Operators";
  }
  const auto slots = state.selection.slots();
  return "Swap " + app::operator_slot_label(slots[0]) + " and " +
         app::operator_slot_label(slots[1]);
}

void copy_operator_command(OperatorCommandContext &context) {
  const int primary = context.state.selection.primary;
  if (primary < 0) {
    megatoy::status::warning("Select an operator to copy.");
    return;
  }

  context.clipboard = ym2612::copy_operator(context.instrument, primary);
  context.clipboard.text = ym2612::format_operator_lines(
      context.instrument, context.state.selection.slots());
  ImGui::SetClipboardText(context.clipboard.text.c_str());
  megatoy::status::info("Copied " + joined(context.state.selection) + ".");
}

void paste_operator_command(OperatorCommandContext &context) {
  auto &state = context.state;
  const TextPaste paste = read_text_paste(state, context.clipboard);

  if (uses_text(paste)) {
    if (paste.targets.empty()) {
      megatoy::status::warning("Select an operator to paste into.");
      return;
    }
    as_step(context, "Paste to " + joined(paste.targets), [&]() {
      for (const auto &target : paste.targets) {
        ym2612::OperatorClipboard row;
        row.has_value = true;
        row.op = paste.rows[target.row];
        ym2612::paste_operator(context.instrument, target.slot, row);
      }
    });
    if (paste.rows.size() == 1) {
      megatoy::status::success("Pasted into " + joined(paste.targets) + ".");
    } else {
      megatoy::status::success("Pasted " +
                               std::to_string(paste.targets.size()) +
                               " operators into " + joined(paste.targets) +
                               ".");
    }
    return;
  }

  if (!context.clipboard.has_value) {
    megatoy::status::warning("Copy an operator first.");
    return;
  }

  const auto targets = state.selection.slots();
  if (targets.empty()) {
    megatoy::status::warning("Select an operator to paste into.");
    return;
  }

  as_step(context, paste_operator_label(state), [&]() {
    for (int slot : targets) {
      ym2612::paste_operator(context.instrument, slot, context.clipboard);
    }
  });

  megatoy::status::success("Pasted into " + joined(state.selection) + ".");
}

void swap_operators_command(OperatorCommandContext &context) {
  auto &state = context.state;
  if (state.selection.count() != 2) {
    megatoy::status::warning("Select exactly two operators to swap.");
    return;
  }

  const auto slots = state.selection.slots();
  as_step(context, swap_operators_label(state), [&]() {
    ym2612::swap_operators(context.instrument, slots[0], slots[1]);
  });

  megatoy::status::success("Swapped " + app::operator_slot_label(slots[0]) +
                           " and " + app::operator_slot_label(slots[1]) + ".");
}

void operator_command_items(MenuBuilder &menu,
                            OperatorCommandContext &context) {
  const auto &state = context.state;
  const bool mac_behavior = ImGui::GetIO().ConfigMacOSXBehaviors;

  if (menu.item(copy_operator_label(state).c_str(),
                mac_behavior ? "Cmd+C" : "Ctrl+C", false,
                can_copy_operator(state))) {
    copy_operator_command(context);
  }
  menu.disabled_hint("Click an operator to select it.");

  const TextPaste paste = read_text_paste(state, context.clipboard);
  const bool paste_enabled = can_paste(state, context.clipboard, paste);
  if (menu.item(paste_label(state, paste).c_str(),
                mac_behavior ? "Cmd+V" : "Ctrl+V", false, paste_enabled)) {
    paste_operator_command(context);
  }
  menu.disabled_hint(context.clipboard.has_value || !paste.rows.empty()
                         ? "Select the operators to paste into."
                         : "Copy an operator first.");

  if (menu.item(swap_operators_label(state).c_str(),
                mac_behavior ? "Cmd+Shift+X" : "Ctrl+Shift+X", false,
                can_swap_operators(state))) {
    swap_operators_command(context);
  }
  menu.disabled_hint("Shift-click to select exactly two operators.");
}

void render_operator_command_items(OperatorCommandContext &context) {
  ImGuiMenuBuilder menu;
  operator_command_items(menu, context);
}

} // namespace ui
