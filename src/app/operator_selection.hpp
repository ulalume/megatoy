#pragma once

#include "patches/patch_document.hpp"
#include "ym2612/operator_edit.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace app {

/// Which operators an edit applies to, by display slot: 0..3 is OP1..OP4.
/// `primary`, the one touched last, is what an edit of several is measured
/// from; -1 exactly when none is selected.
struct OperatorSelection {
  uint8_t selected = 0;
  int primary = -1;

  bool empty() const { return selected == 0; }
  bool contains(int slot) const;
  int count() const;
  /// Selected slots in ascending order.
  std::vector<int> slots() const;

  void clear();

  /// A plain click, or an edit outside the selection: collapse onto this one.
  void select_only(int slot);

  /// Shift and a click: add if absent, remove if present. Removing the lead
  /// hands it to the lowest operator still selected.
  void toggle_extend(int slot);

  /// Shift and an edit: extend, never remove -- a shift-drag must not abandon
  /// the operator under the cursor.
  void extend(int slot);

  /// An edit inside the selection: keep the group, move only the lead.
  /// Without it, dragging one of two selected operators would drop the other.
  void touch(int slot);
};

/// What is picked in one document's editor.
struct OperatorEdit {
  OperatorSelection selection;
  /// What the edit being made is measured from.
  ym2612::OperatorEditBaseline baseline;
  /// The patch the selection was made in.
  patches::PatchSource source;
};

/// "OP1".."OP4".
std::string operator_slot_label(int slot);

/// "OP1, OP3", or an empty string when nothing is selected.
std::string operator_selection_label(const OperatorSelection &selection);

} // namespace app
