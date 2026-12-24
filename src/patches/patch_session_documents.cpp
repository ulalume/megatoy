#include "patch_session.hpp"

#include <algorithm>
#include <iterator>
#include <utility>

namespace patches {

DocumentId PatchSession::open_document(const ym2612::Patch &patch,
                                       PatchSource source, bool pinned) {
  auto &document = create_document(pinned);
  assign_patch(document, patch, std::move(source));
  return document.id();
}

DocumentId PatchSession::open_new_document() {
  auto patch = default_patch();
  patch.name.clear();
  return place_document(patch, {}, /*pinned=*/true);
}

DocumentId PatchSession::show(PatchDocument &document, bool pinned) {
  activate(document.id());
  if (pinned) {
    document.set_pinned(true);
  }
  return document.id();
}

std::optional<DocumentId> PatchSession::preview_document_id() const {
  for (const auto &document : documents_) {
    if (!document->pinned()) {
      return document->id();
    }
  }
  return std::nullopt;
}

bool PatchSession::pin(DocumentId id) {
  auto *document = find_document(id);
  if (document == nullptr) {
    return false;
  }
  document->set_pinned(true);
  return true;
}

void PatchSession::pin_modified_documents() {
  for (auto &document : documents_) {
    if (!document->pinned() && document->is_modified()) {
      document->set_pinned(true);
    }
  }
}

DocumentId PatchSession::place_document(const ym2612::Patch &patch,
                                        PatchSource source, bool pinned,
                                        bool reuse_preview) {
  PatchDocument *target = nullptr;
  if (const auto preview = preview_document_id(); preview && reuse_preview) {
    auto *document = find_document(*preview);
    if (document->is_modified()) {
      document->set_pinned(true);
    } else {
      target = document;
    }
  }
  if (target == nullptr) {
    target = &create_document(pinned);
  }
  target->set_pinned(pinned);
  activate(target->id());
  assign_patch(*target, patch, std::move(source));
  return target->id();
}

std::optional<DocumentId>
PatchSession::open_or_activate(const PatchEntry &entry, bool pinned,
                               bool reuse_preview) {
  auto source = source_of(entry);
  for (const auto &document : documents_) {
    if (document->source() == source) {
      return show(*document, pinned);
    }
  }
  ym2612::Patch patch;
  if (!repository_->load_patch(entry, patch)) {
    return std::nullopt;
  }
  return place_document(patch, std::move(source), pinned, reuse_preview);
}

DocumentId
PatchSession::open_or_activate_patch(const ym2612::Patch &patch,
                                     const std::filesystem::path &source_path,
                                     bool pinned) {
  PatchSource source{source_path.lexically_normal(), {}};
  for (const auto &document : documents_) {
    if (!source.file.empty() && document->source().file == source.file &&
        same_sound(document->original_patch(), patch)) {
      return show(*document, pinned);
    }
  }
  return place_document(patch, std::move(source), pinned);
}

std::optional<DocumentId>
PatchSession::find_document_with_sound(const ym2612::Patch &patch) const {
  if (same_sound(active_document().patch(), patch)) {
    return active_id_;
  }
  for (const auto &document : documents_) {
    if (same_sound(document->patch(), patch)) {
      return document->id();
    }
  }
  return std::nullopt;
}

std::optional<DocumentId>
PatchSession::open_path(const std::filesystem::path &path, bool pinned) {
  const auto *entry =
      repository_->find_entry(PatchSource{path.lexically_normal(), {}});
  if (entry == nullptr) {
    return std::nullopt;
  }
  return open_or_activate(*entry, pinned);
}

void PatchSession::remember_open_documents() {
  std::vector<OpenPatchRecord> records;
  int active = -1;
  for (const auto &document : documents_) {
    if (document->source().file.empty()) {
      continue;
    }
    if (document->id() == active_id_) {
      active = static_cast<int>(records.size());
    }
    records.push_back({remembered_path(*document), document->pinned()});
  }
  preferences_.set_open_patches(std::move(records), active);
}

std::string PatchSession::remembered_path(const PatchDocument &document) const {
  return document.source().file.empty()
             ? std::string{}
             : repository_->path_of(document.source());
}

bool PatchSession::reopen_changed(const std::string &path,
                                  const ym2612::Patch &patch) {
  const auto *entry = path.empty() ? nullptr : find_entry(path);
  if (entry == nullptr || !open_or_activate(*entry, /*pinned=*/false)) {
    return false;
  }
  auto &shown = current_patch();
  if (!same_sound(shown, patch)) {
    auto name = std::move(shown.name);
    shown = patch;
    shown.name = std::move(name);
  }
  return true;
}

bool PatchSession::restore_open_documents() {
  const auto records = preferences_.open_patches();
  const int active = preferences_.active_open_patch();
  const auto initial = active_id_;
  std::optional<DocumentId> first;
  std::optional<DocumentId> to_activate;
  bool have_preview = false;
  for (std::size_t i = 0; i < records.size(); ++i) {
    const auto *entry = find_entry(records[i].path);
    const auto patch = read_document_file(*repository_, entry, records[i].path);
    if (!patch) {
      continue;
    }
    const bool pinned = records[i].pinned || have_preview;
    have_preview = have_preview || !pinned;
    const auto id = open_document(
        *patch,
        entry != nullptr ? source_of(*entry) : PatchSource{records[i].path, {}},
        pinned);
    if (!first) {
      first = id;
    }
    if (static_cast<int>(i) == active) {
      to_activate = id;
    }
  }
  if (!first) {
    return false;
  }
  activate(to_activate.value_or(*first));
  close_document(initial);
  return true;
}

bool PatchSession::can_close_document(DocumentId id) const {
  const auto *document = find_document(id);
  if (document == nullptr) {
    return false;
  }
  if (documents_.size() > 1 || document->is_modified()) {
    return true;
  }
  return document->patch() != default_patch();
}

bool PatchSession::close_document(DocumentId id) {
  if (find_document(id) == nullptr) {
    return false;
  }
  if (documents_.size() == 1) {
    auto &replacement = create_document(/*pinned=*/false);
    assign_default_patch(replacement);
    activate(replacement.id());
  }
  const auto it =
      std::find_if(documents_.begin(), documents_.end(),
                   [id](const auto &document) { return document->id() == id; });
  if (id == active_id_) {
    const auto neighbour =
        std::next(it) != documents_.end() ? std::next(it) : std::prev(it);
    activate((*neighbour)->id());
  }
  documents_.erase(it);
  return true;
}

} // namespace patches
