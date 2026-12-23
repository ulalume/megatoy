#include "app/history.hpp"
#include "support/test.hpp"

#include <cstdint>
#include <string>

namespace {

/// A patch changed step by step, told by its feedback.
struct EditedPatch {
  explicit EditedPatch(std::size_t max_steps = 256) : history(max_steps) {}

  app::History history;
  app::History::Snapshot now;
  std::uint8_t &feedback = now.patch.instrument.feedback;

  bool change(int value, const std::string &label,
              const std::string &merge_key = {}) {
    history.begin(label, merge_key, now);
    feedback = static_cast<std::uint8_t>(value);
    return history.commit(now);
  }
  void undo() {
    if (const auto *step = history.undo()) {
      now = step->before;
    }
  }
  void redo() {
    if (const auto *step = history.redo()) {
      now = step->after;
    }
  }
};

TEST_CASE("merge undo redo and new edit") {
  EditedPatch patch;
  auto &history = patch.history;
  patch.feedback = 0;
  CHECK(history.undo_label().empty());
  CHECK(history.redo_label().empty());
  patch.undo();
  patch.redo();
  CHECK(patch.feedback == 0);
  patch.change(1, "Feedback 1", "feedback");
  patch.change(3, "Feedback 3", "feedback");
  CHECK(history.undo_label() == "Feedback 3");
  patch.undo();
  CHECK(patch.feedback == 0);
  CHECK(!history.can_undo());
  CHECK(history.redo_label() == "Feedback 3");
  patch.redo();
  CHECK(patch.feedback == 3);
  patch.undo();
  patch.change(5, "Feedback 5");
  CHECK(!history.can_redo());
  patch.undo();
  CHECK(patch.feedback == 0);
}

TEST_CASE("edits with different merge keys stay apart") {
  EditedPatch patch;
  patch.change(1, "First", "first");
  patch.change(2, "Second", "second");
  patch.undo();
  CHECK(patch.history.undo_label() == "First");
}

TEST_CASE("empty and cancelled steps preserve redo") {
  EditedPatch patch;
  auto &history = patch.history;
  patch.feedback = 0;
  patch.change(2, "Feedback");
  patch.undo();
  CHECK(!patch.change(0, "Unchanged"));
  CHECK(!history.can_undo());
  CHECK(history.redo_label() == "Feedback");
  CHECK(!history.commit(patch.now));
  auto other = patch.now;
  other.patch.instrument.feedback = 4;
  history.begin("Cancelled", "", patch.now);
  history.cancel();
  CHECK(!history.commit(other));
  CHECK(history.redo_label() == "Feedback");
  patch.redo();
  CHECK(patch.feedback == 2);
}

TEST_CASE("history capacity keeps the most recent edits") {
  for (const std::size_t capacity : {0u, 2u}) {
    EditedPatch patch(capacity);
    auto &history = patch.history;
    patch.feedback = 0;
    patch.change(1, "One");
    patch.change(2, "Two");
    patch.change(3, "Three");
    patch.undo();
    CHECK(patch.feedback == 2);
    if (capacity == 2) {
      CHECK(history.undo_label() == "Two");
      patch.undo();
      CHECK(patch.feedback == 1);
    }
    CHECK(!history.can_undo());
    patch.undo();
    CHECK(patch.feedback == (capacity == 2 ? 1 : 2));
    while (history.can_redo()) {
      patch.redo();
    }
    CHECK(patch.feedback == 3);
  }
}

TEST_CASE("clear drops every step and the open one") {
  EditedPatch patch;
  auto &history = patch.history;
  patch.change(1, "One");
  patch.change(2, "Two");
  patch.undo();
  history.begin("Pending", "", patch.now);
  patch.feedback = 7;
  history.clear();
  CHECK(!history.commit(patch.now));
  CHECK(!history.can_undo());
  CHECK(!history.can_redo());
  CHECK(history.undo_label().empty());
  CHECK(history.redo_label().empty());
}

TEST_CASE("only the first of merged changes says whether the file changed") {
  EditedPatch patch;
  auto &history = patch.history;
  patch.now.source.file = "a.dmp";
  patch.change(1, "First", "key");
  patch.now.source.file = "b.dmp";
  patch.change(2, "Second", "key");
  CHECK(!history.undo()->changed_file);

  history.begin("Detached", "", patch.now);
  patch.now.source.file.clear();
  CHECK(history.commit(patch.now));
  CHECK(history.undo()->changed_file);
}

} // namespace
