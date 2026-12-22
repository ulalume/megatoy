#pragma once

#include "app/context.hpp"
#include "patches/patch_document.hpp"
#include "ym2612/operator_edit.hpp"
#include "ym2612/operator_text.hpp"
#include <string>
#include <vector>

/// What is done with the operators picked in a document's editor. Each change
/// is one undo step on that document. A command posts a toast saying what it
/// did, or why it could not.
namespace app {

/// The document's selection, dropped once the document holds another patch
/// than the one it was made in. What Patch Lab makes keeps it.
OperatorEdit &operator_edit(AppContext &ctx,
                            const patches::PatchDocument &document);

/// Labels naming the target, as the undo entries do: "Copy OP2", "Swap OP1
/// and OP3".
std::string copy_operators_label(const OperatorSelection &selection);
std::string swap_operators_label(const OperatorSelection &selection);

bool can_swap_operators(const OperatorSelection &selection);

/// What a paste would write, and where.
struct OperatorPaste {
  /// "Paste to OP1, OP3".
  std::string label;
  std::vector<ym2612::OperatorClipboard> rows;
  std::vector<ym2612::OperatorPasteTarget> targets;

  bool possible() const { return !targets.empty(); }
};

/// The operators in `text`, the system clipboard's, or the app's own copy
/// where the text holds none or is that copy.
OperatorPaste operator_paste(AppContext &ctx,
                             const patches::PatchDocument &document,
                             const std::string &text);

/// Fills AppState::operator_clipboard; false with nothing selected.
bool copy_operators(AppContext &ctx, const patches::PatchDocument &document);
void paste_operators(AppContext &ctx, patches::PatchDocument &document,
                     const std::string &text);
void swap_operators(AppContext &ctx, patches::PatchDocument &document);

/// Operator `source` of `from`, let go of on `slot` of `document`: the two
/// swapped, or copied over with `copy`. From another document it is always
/// copied.
void drop_operator(AppContext &ctx, const patches::PatchDocument &from,
                   int source, patches::PatchDocument &document, int slot,
                   bool copy);

} // namespace app
