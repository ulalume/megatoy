#include "history/snapshot_entry.hpp"
#include "support/test.hpp"

#include <string>

// The undo stack drops a step whose before and after are identical. Correct
// on its own terms, and also how a commit taken on the wrong side of the
// write vanishes without a trace.

namespace {

// Never invoked; undo/redo would need an AppContext and none of this does.
history::SnapshotEntry<int>::ApplyFn ignore_apply() {
  return [](AppContext &, const int &) {};
}

TEST_CASE("an unchanged value produces no entry") {
  auto entry = history::make_snapshot_entry<int>("Total Level", "op0.tl", 7, 7,
                                                 ignore_apply());
  CHECK(entry == nullptr);
}

TEST_CASE("a changed value produces an entry") {
  auto entry = history::make_snapshot_entry<int>("Total Level", "op0.tl", 7, 9,
                                                 ignore_apply());
  CHECK(entry != nullptr);
  CHECK(entry->label() == "Total Level");
  CHECK(entry->merge_key() == "op0.tl");
}

// A drag reports many edits; they collapse into the one the user made.
TEST_CASE("entries sharing a merge key collapse") {
  auto first = history::make_snapshot_entry<int>("Total Level", "op0.tl", 7, 9,
                                                 ignore_apply());
  auto second = history::make_snapshot_entry<int>("Total Level", "op0.tl", 9,
                                                  20, ignore_apply());
  CHECK(first != nullptr);
  CHECK(second != nullptr);
  CHECK(first->try_merge(*second));
}

TEST_CASE("entries with different merge keys stay apart") {
  auto first = history::make_snapshot_entry<int>("Total Level", "op0.tl", 7, 9,
                                                 ignore_apply());
  auto second = history::make_snapshot_entry<int>("Attack Rate", "op0.ar", 3, 4,
                                                  ignore_apply());
  CHECK(!first->try_merge(*second));
}

// Instant edits carry no merge key: toggling on then off must not collapse
// into one step that undoes to nothing.
TEST_CASE("entries without a merge key never collapse") {
  auto first =
      history::make_snapshot_entry<int>("OP1 Enable", "", 0, 1, ignore_apply());
  auto second =
      history::make_snapshot_entry<int>("OP1 Enable", "", 1, 0, ignore_apply());
  CHECK(first != nullptr);
  CHECK(second != nullptr);
  CHECK(first->merge_key().empty());
  CHECK(!first->try_merge(*second));
}

} // namespace

