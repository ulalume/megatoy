#include "app/history.hpp"

#include <algorithm>
#include <utility>

namespace app {

History::History(std::size_t max_steps)
    : max_steps_(std::max<std::size_t>(max_steps, 1)) {}

void History::begin(std::string label, std::string merge_key, Snapshot before) {
  open_ = Step{std::move(label), std::move(merge_key), std::move(before), {}};
}

bool History::commit(const Snapshot &after) {
  auto step = std::exchange(open_, std::nullopt);
  if (!step || step->before == after) {
    return false;
  }
  redo_.clear();
  if (!undo_.empty() && !step->merge_key.empty() &&
      undo_.back().merge_key == step->merge_key) {
    undo_.back().label = std::move(step->label);
    undo_.back().after = after;
    return true;
  }
  step->changed_file = step->before.source.file != after.source.file;
  step->after = after;
  undo_.push_back(std::move(*step));
  if (undo_.size() > max_steps_) {
    undo_.erase(undo_.begin());
  }
  return true;
}

void History::clear() {
  undo_.clear();
  redo_.clear();
  cancel();
}

std::string_view History::undo_label() const {
  return can_undo() ? undo_.back().label : std::string_view{};
}

std::string_view History::redo_label() const {
  return can_redo() ? redo_.back().label : std::string_view{};
}

const History::Step *History::move_last(std::vector<Step> &from,
                                        std::vector<Step> &to) {
  if (from.empty()) {
    return nullptr;
  }
  cancel();
  to.push_back(std::move(from.back()));
  from.pop_back();
  return &to.back();
}

} // namespace app
