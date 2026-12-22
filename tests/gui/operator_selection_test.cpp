#include "gui/components/operator_selection.hpp"
#include "support/test.hpp"

namespace {

using ui::OperatorSelection;

TEST_CASE("a fresh selection is empty") {
  OperatorSelection selection;
  CHECK(selection.empty());
  CHECK(selection.primary == -1);
  CHECK(selection.count() == 0);
  CHECK(ui::operator_selection_label(selection).empty());
}

TEST_CASE("a plain click collapses the selection") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.extend(1);
  CHECK(selection.count() == 2);

  selection.select_only(2);
  CHECK(selection.count() == 1);
  CHECK(selection.contains(2));
  CHECK(!selection.contains(0));
  CHECK(!selection.contains(1));
  CHECK(selection.primary == 2);
}

// The sequence from the feature's own description: edit OP1, shift-click
// OP2, then plain-click OP3.
TEST_CASE("the documented walkthrough") {
  OperatorSelection selection;

  selection.touch(0);
  CHECK(selection.contains(0));
  CHECK(selection.primary == 0);

  selection.extend(1);
  CHECK(selection.contains(0));
  CHECK(selection.contains(1));
  CHECK(selection.primary == 1);

  selection.select_only(2);
  CHECK(selection.count() == 1);
  CHECK(selection.contains(2));
  CHECK(selection.primary == 2);
}

TEST_CASE("editing inside the selection keeps the group") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.extend(1);

  selection.touch(0);
  CHECK(selection.count() == 2);
  CHECK(selection.contains(0));
  CHECK(selection.contains(1));
  CHECK(selection.primary == 0);
}

TEST_CASE("editing outside the selection resets it") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.extend(1);

  selection.touch(3);
  CHECK(selection.count() == 1);
  CHECK(selection.contains(3));
  CHECK(selection.primary == 3);
}

TEST_CASE("shift click removes an already selected operator") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.toggle_extend(1);
  selection.toggle_extend(2);
  CHECK(selection.count() == 3);

  selection.toggle_extend(1);
  CHECK(selection.count() == 2);
  CHECK(!selection.contains(1));
  // Removing a follower leaves the lead alone.
  CHECK(selection.primary == 2);
}

TEST_CASE("removing the lead hands it on") {
  OperatorSelection selection;
  selection.select_only(1);
  selection.toggle_extend(3);
  CHECK(selection.primary == 3);

  selection.toggle_extend(3);
  CHECK(selection.count() == 1);
  CHECK(selection.primary == 1);
}

TEST_CASE("removing the last operator empties the selection") {
  OperatorSelection selection;
  selection.select_only(2);
  selection.toggle_extend(2);
  CHECK(selection.empty());
  CHECK(selection.primary == -1);
}

// Shift-dragging a slider on an operator that is already selected must not
// take it back out of the selection halfway through the drag.
TEST_CASE("extend never removes") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.extend(1);
  selection.extend(1);
  CHECK(selection.count() == 2);
  CHECK(selection.contains(1));
  CHECK(selection.primary == 1);
}

TEST_CASE("out of range slots are ignored") {
  OperatorSelection selection;
  selection.select_only(0);

  selection.select_only(4);
  selection.extend(-1);
  selection.toggle_extend(9);
  selection.touch(4);

  CHECK(selection.count() == 1);
  CHECK(selection.contains(0));
  CHECK(selection.primary == 0);
}

TEST_CASE("labels read in display order") {
  CHECK(ui::operator_slot_label(0) == "OP1");
  CHECK(ui::operator_slot_label(3) == "OP4");

  OperatorSelection selection;
  selection.select_only(2);
  selection.extend(0);
  CHECK(ui::operator_selection_label(selection) == "OP1, OP3");
}

TEST_CASE("clear drops the lead") {
  OperatorSelection selection;
  selection.select_only(0);
  selection.extend(2);
  selection.clear();
  CHECK(selection.empty());
  CHECK(selection.primary == -1);
  CHECK(selection.slots().empty());
}

} // namespace

