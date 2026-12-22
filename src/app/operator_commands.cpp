#include "app/operator_commands.hpp"

#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include <algorithm>

namespace app {
namespace {

/// Makes `change` to the document's instrument one undo step. Without a merge
/// key: two pastes in a row stay two steps.
template <class Change>
void as_step(AppContext &ctx, patches::PatchDocument &document,
             const std::string &label, Change change) {
  begin_change(ctx, document.id(), label, {});
  change(document.patch().instrument);
  commit_change(ctx);
}

std::string joined(const std::vector<ym2612::OperatorPasteTarget> &targets) {
  std::string label;
  for (const auto &target : targets) {
    if (!label.empty()) {
      label += ", ";
    }
    label += operator_slot_label(target.slot);
  }
  return label;
}

} // namespace

OperatorEdit &operator_edit(AppContext &ctx,
                            const patches::PatchDocument &document) {
  auto &edit = ctx.state.operator_edits[document.id()];
  if (edit.patch_path != document.selection_path()) {
    edit = OperatorEdit{};
    edit.patch_path = document.selection_path();
  }
  return edit;
}

std::string copy_operators_label(const OperatorSelection &selection) {
  return selection.empty() ? "Copy Operator"
                           : "Copy " + operator_selection_label(selection);
}

std::string swap_operators_label(const OperatorSelection &selection) {
  if (!can_swap_operators(selection)) {
    return "Swap Operators";
  }
  const auto slots = selection.slots();
  return "Swap " + operator_slot_label(slots[0]) + " and " +
         operator_slot_label(slots[1]);
}

bool can_swap_operators(const OperatorSelection &selection) {
  return selection.count() == 2;
}

OperatorPaste operator_paste(AppContext &ctx,
                             const patches::PatchDocument &document,
                             const std::string &text) {
  const auto &clipboard = ctx.state.operator_clipboard;
  const auto &selection = operator_edit(ctx, document).selection;
  OperatorPaste paste;
  for (const auto &op : ym2612::parse_operator_lines(text)) {
    ym2612::OperatorClipboard row;
    row.has_value = true;
    row.op = op;
    paste.rows.push_back(row);
  }
  // A single operator's own copy also holds the feedback its text leaves out.
  if (clipboard.has_value && (paste.rows.empty() || (paste.rows.size() == 1 &&
                                                     clipboard.text == text))) {
    paste.rows = {clipboard};
  }
  paste.targets =
      ym2612::operator_paste_targets(paste.rows.size(), selection.slots());
  const auto where = paste.possible() ? joined(paste.targets)
                                      : operator_selection_label(selection);
  paste.label = where.empty() ? "Paste Operator" : "Paste to " + where;
  return paste;
}

bool copy_operators(AppContext &ctx, const patches::PatchDocument &document) {
  const auto &selection = operator_edit(ctx, document).selection;
  if (selection.empty()) {
    megatoy::status::warning("Select an operator to copy.");
    return false;
  }
  const auto &instrument = document.patch().instrument;
  auto &clipboard = ctx.state.operator_clipboard;
  clipboard = ym2612::copy_operator(instrument, selection.primary);
  clipboard.text = ym2612::format_operator_lines(instrument, selection.slots());
  megatoy::status::info("Copied " + operator_selection_label(selection) + ".");
  return true;
}

void paste_operators(AppContext &ctx, patches::PatchDocument &document,
                     const std::string &text) {
  const OperatorPaste paste = operator_paste(ctx, document, text);
  if (paste.rows.empty()) {
    megatoy::status::warning("Copy an operator first.");
    return;
  }
  if (!paste.possible()) {
    megatoy::status::warning("Select an operator to paste into.");
    return;
  }
  as_step(ctx, document, paste.label, [&](auto &instrument) {
    for (const auto &target : paste.targets) {
      ym2612::paste_operator(instrument, target.slot, paste.rows[target.row]);
    }
  });
  const std::string what = paste.rows.size() == 1
                               ? "Pasted into "
                               : "Pasted " +
                                     std::to_string(paste.targets.size()) +
                                     " operators into ";
  megatoy::status::success(what + joined(paste.targets) + ".");
}

void swap_operators(AppContext &ctx, patches::PatchDocument &document) {
  const auto &selection = operator_edit(ctx, document).selection;
  if (!can_swap_operators(selection)) {
    megatoy::status::warning("Select exactly two operators to swap.");
    return;
  }
  const auto slots = selection.slots();
  as_step(ctx, document, swap_operators_label(selection),
          [&](auto &instrument) {
            ym2612::swap_operators(instrument, slots[0], slots[1]);
          });
  megatoy::status::success("Swapped " + operator_slot_label(slots[0]) +
                           " and " + operator_slot_label(slots[1]) + ".");
}

void drop_operator(AppContext &ctx, const patches::PatchDocument &from,
                   int source, patches::PatchDocument &document, int slot,
                   bool copy) {
  const bool from_other_patch = from.id() != document.id();
  if (!copy && !from_other_patch) {
    const std::string label =
        "Swap " + operator_slot_label(std::min(source, slot)) + " and " +
        operator_slot_label(std::max(source, slot));
    as_step(ctx, document, label, [&](auto &instrument) {
      ym2612::swap_operators(instrument, source, slot);
    });
    megatoy::status::success(label + ".");
    return;
  }
  const std::string to = operator_slot_label(slot);
  const std::string dragged =
      operator_slot_label(source) +
      (from_other_patch ? " of " + from.patch().name : "");
  const auto copied = ym2612::copy_operator(from.patch().instrument, source);
  as_step(ctx, document, "Copy " + dragged + " to " + to,
          [&](auto &instrument) {
            ym2612::paste_operator(instrument, slot, copied);
          });
  megatoy::status::success("Copied " + dragged + " to " + to + ".");
}

} // namespace app
