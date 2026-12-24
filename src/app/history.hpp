#pragma once

#include "patches/patch_document.hpp"
#include "patches/relocation.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace app {

/// The undo and redo steps of one document.
class History {
public:
  using Snapshot = patches::PatchDocument::Snapshot;

  struct Step {
    std::string label;
    std::string merge_key;
    Snapshot before;
    Snapshot after;
    /// The change gave the document another file, or none. Changes merged in
    /// later leave this as it is.
    bool changed_file = false;
  };

  explicit History(std::size_t max_steps = 256);

  /// Opens a step at the state it returns to, in place of one still open.
  void begin(std::string label, std::string merge_key, Snapshot before);
  /// Closes the open step. It is kept when `after` differs, as part of the
  /// last one if both have the same merge key; returns whether it was.
  bool commit(const Snapshot &after);
  void cancel() { open_.reset(); }
  void clear();
  /// Has the steps lead to where a renamed or moved file is now.
  void follow(const patches::Relocation &relocation);

  /// Whether the open step has changed how `document` sounds. A control let go
  /// as it was leaves its step open, and another file may come after it.
  bool is_editing(const patches::PatchDocument &document) const {
    return open_ && open_->before.source == document.source() &&
           !ym2612::same_sound(open_->before.patch, document.patch());
  }

  bool can_undo() const { return !undo_.empty(); }
  bool can_redo() const { return !redo_.empty(); }
  /// Empty when there is nothing to undo or redo.
  std::string_view undo_label() const;
  std::string_view redo_label() const;

  /// The step to take back or to repeat, valid until the next change here;
  /// null when there is none. A step still open is dropped.
  const Step *undo() { return move_last(undo_, redo_); }
  const Step *redo() { return move_last(redo_, undo_); }

private:
  const Step *move_last(std::vector<Step> &from, std::vector<Step> &to);

  std::size_t max_steps_;
  std::vector<Step> undo_;
  std::vector<Step> redo_;
  std::optional<Step> open_;
};

} // namespace app
