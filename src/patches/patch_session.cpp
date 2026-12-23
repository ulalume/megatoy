#include "patch_session.hpp"

#include "formats/patch_io.hpp"
#include "platform/host.hpp"
#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace patches {

PatchSession::PatchSession(megatoy::system::PathService &directories,
                           PreferenceManager &preferences,
                           PersistentParseCache *persistent_cache)
    : directories_(directories), preferences_(preferences),
      repository_(std::make_unique<PatchRepository>(
          preferences_.workspace(), directories_.paths().builtin_presets_root,
          directories_.paths().builtin_presets_metadata, persistent_cache)) {
  repository_->set_show_builtin_presets(preferences_.show_builtin_presets());
  active_id_ = create_document(/*pinned=*/false).id();
  // A saved list can still hold a folder inside another.
  absorb_nested_folders();
}

PatchDocument *PatchSession::find_document(DocumentId id) {
  return const_cast<PatchDocument *>(std::as_const(*this).find_document(id));
}

const PatchDocument *PatchSession::find_document(DocumentId id) const {
  for (const auto &document : documents_) {
    if (document->id() == id) {
      return document.get();
    }
  }
  return nullptr;
}

bool PatchSession::activate(DocumentId id) {
  auto *document = find_document(id);
  if (document == nullptr) {
    return false;
  }
  if (id == active_id_) {
    return true;
  }
  active_id_ = id;
  remember_last_patch();
  platform::host::current_patch_changed(document->patch());
  return true;
}

std::size_t PatchSession::modified_document_count() const {
  return static_cast<std::size_t>(std::count_if(
      documents_.begin(), documents_.end(),
      [](const auto &document) { return document->is_modified(); }));
}

void PatchSession::mark_all_clean() {
  for (auto &document : documents_) {
    document->mark_as_clean();
  }
}

PatchDocument &PatchSession::create_document(bool pinned) {
  documents_.push_back(std::make_unique<PatchDocument>(next_id_++));
  documents_.back()->set_pinned(pinned);
  return *documents_.back();
}

void PatchSession::set_source(PatchDocument &document, PatchSource source,
                              bool remember) {
  source.file = source.file.lexically_normal();
  if (source.item.empty() &&
      formats::lowercase_extension(source.file) == ".ginpkg") {
    source.item = "latest";
  }
  document.set_source(std::move(source));
  if (remember && document.id() == active_id_) {
    remember_last_patch();
  }
}

void PatchSession::remember_last_patch() {
  preferences_.set_last_patch_path(
      repository_->to_relative_path(active_document().source().file)
          .generic_string());
}

void PatchSession::show_untitled(ym2612::Patch patch) {
  patch.name.clear();
  current_patch() = std::move(patch);
  set_source(active_document(), {});
}

PatchSession::DefaultPatch PatchSession::default_patch_source() const {
  const auto &paths = directories_.paths();
  const auto init_patch_path = paths.builtin_presets_root / "init.dmp";
  std::error_code ec;

  if (!paths.builtin_presets_root.empty() &&
      std::filesystem::exists(init_patch_path, ec)) {
    auto load_result = formats::load_patch_from_file(init_patch_path);
    if (load_result.status == formats::PatchLoadStatus::Success) {
      return {std::move(load_result.patches[0]), init_patch_path};
    }
  }

  DefaultPatch fallback;
  fallback.patch.name.clear();
  fallback.patch.global = {
      .dac_enable = false,
      .lfo_enable = false,
      .lfo_frequency = 0,
  };

  fallback.patch.channel = {
      .left_speaker = true,
      .right_speaker = true,
      .amplitude_modulation_sensitivity = 0,
      .frequency_modulation_sensitivity = 0,
  };

  fallback.patch.instrument = {
      .feedback = 7,
      .algorithm = 3,
      .operators =
          {
              {31, 0, 0, 5, 0, 48, 0, 1, 3, 0, false, false},
              {31, 0, 0, 5, 0, 24, 0, 1, 1, 0, false, false},
              {31, 0, 0, 5, 0, 36, 0, 1, 2, 0, false, false},
              {31, 0, 0, 5, 0, 12, 0, 1, 4, 0, false, false},
          },
  };
  return fallback;
}

ym2612::Patch PatchSession::default_patch() const {
  return default_patch_source().patch;
}

void PatchSession::initialize_patch_defaults() {
  assign_default_patch(active_document());
}

void PatchSession::assign_default_patch(PatchDocument &document) {
  auto [patch, file] = default_patch_source();
  assign_patch(document, patch, {std::move(file), {}}, /*remember=*/false);
}

bool PatchSession::restore_patch(const std::filesystem::path &relative_path) {
  std::error_code error;
  const auto *entry = find_entry(relative_path.generic_string());
  ym2612::Patch patch;
  if (entry == nullptr ||
      !std::filesystem::exists(repository_->to_absolute_path(relative_path),
                               error) ||
      !repository_->load_patch(*entry, patch)) {
    return false;
  }
  set_current_patch(patch, source_of(*entry));
  return true;
}

const PatchEntry *
PatchSession::find_entry(const std::string &relative_path) const {
  return repository_->find_entry(relative_path);
}

const PatchEntry *
PatchSession::document_entry(const PatchDocument &document) const {
  return repository_->find_entry(document.source());
}

void PatchSession::set_current_patch(const ym2612::Patch &patch,
                                     PatchSource source) {
  assign_patch(active_document(), patch, std::move(source));
  platform::host::current_patch_changed(current_patch());
}

void PatchSession::assign_patch(PatchDocument &document,
                                const ym2612::Patch &patch, PatchSource source,
                                bool remember) {
  document.patch() = patch;
  set_source(document, std::move(source), remember);
  const auto &file = document.source().file;
  if (!file.empty() && !formats::holds_several_patches(file)) {
    document.set_file_identity(file);
  }
  document.mark_as_clean();
  remember_disk_time(document);
}

std::vector<DiskVersion> PatchSession::take_disk_versions() {
  checked_revision_ = repository_->revision();
  return patches::take_disk_versions(*repository_, documents_);
}

bool PatchSession::outside_file_changed() const {
  return patches::outside_file_changed(*repository_, documents_);
}

void PatchSession::accept_disk_version(DocumentId id, ym2612::Patch patch,
                                       bool replace) {
  auto *document = find_document(id);
  if (document == nullptr) {
    return;
  }
  document->set_original_patch(patch);
  if (replace) {
    document->patch() = patch;
  }
}

void PatchSession::restore_snapshot(DocumentId id,
                                    const PatchSnapshot &snapshot) {
  auto *document = find_document(id);
  if (document == nullptr) {
    return;
  }
  document->restore_contents(snapshot);
  set_source(*document, snapshot.source);
}

void PatchSession::restore_contents(DocumentId id, ym2612::Patch patch) {
  auto *document = find_document(id);
  if (document == nullptr) {
    return;
  }
  patch.name = document->patch().name;
  document->patch() = std::move(patch);
}

} // namespace patches
