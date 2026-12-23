#include "patch_session.hpp"

#include "core/files.hpp"
#include <algorithm>
#include <system_error>
#include <utility>

namespace patches {

template <typename Change>
bool PatchSession::update_entry_metadata(const PatchEntry &entry,
                                         Change &&change) {
  if (entry.is_directory || !repository_->can_edit_metadata(entry)) {
    return false;
  }
  auto metadata = entry.metadata.value_or(PatchMetadata{});
  if (metadata.hash.empty()) {
    ym2612::Patch patch;
    if (repository_->load_patch(entry, patch)) {
      metadata.hash = patch.hash();
    }
  }
  change(metadata);
  if (!repository_->update_patch_metadata(entry.relative_path, metadata)) {
    return false;
  }
  repository_->refresh();
  return true;
}

bool PatchSession::set_entry_rating(const PatchEntry &entry, int stars) {
  stars = std::clamp(stars, 0, 5);
  if (entry.metadata && entry.metadata->star_rating == stars) {
    return true;
  }
  return update_entry_metadata(entry, [stars](PatchMetadata &metadata) {
    metadata.star_rating = stars;
  });
}

bool PatchSession::set_entry_icon(const PatchEntry &entry,
                                  const std::string &icon) {
  if (entry.metadata ? entry.metadata->icon == icon : icon.empty()) {
    return true;
  }
  return update_entry_metadata(
      entry, [&icon](PatchMetadata &metadata) { metadata.icon = icon; });
}

template <typename Change>
bool PatchSession::relocating(const PatchEntry &entry,
                              const std::filesystem::path &to, bool renamed,
                              Change &&change) {
  // The change lists the tree again, and `entry` with it.
  const auto from = entry.full_path;
  // Looked up before the change: once the directory is gone its old path no
  // longer resolves to what is stored.
  std::optional<std::filesystem::path> workspace_folder;
  if (entry.is_directory) {
    if (const auto *folder = preferences_.workspace().find(from)) {
      if (preferences_.workspace_folder_is_protected(folder->path)) {
        return false;
      }
      workspace_folder = folder->path;
    }
  }
  if (!change()) {
    return false;
  }
  if (workspace_folder) {
    preferences_.rename_workspace_folder(*workspace_folder, to);
    repository_->sync_workspace();
  }
  for (const auto &document : documents_) {
    auto source = document->source();
    if (!megatoy::files::within(source.file, from)) {
      continue;
    }
    source.file =
        source.file == from ? to : to / source.file.lexically_relative(from);
    set_source(*document, source);
    // An instrument of a bank has a name of its own; a package is one patch.
    if (renamed && (!formats::holds_several_patches(source.file) ||
                    formats::lowercase_extension(source.file) == ".ginpkg")) {
      document->set_file_identity(source.file);
    }
  }
  return true;
}

bool PatchSession::rename_patch(const PatchEntry &entry,
                                const std::string &new_stem) {
  return relocating(entry, renamed_path(entry, new_stem), /*renamed=*/true,
                    [&] { return repository_->rename_patch(entry, new_stem); });
}

template <typename Remove>
auto PatchSession::detaching(const PatchEntry &entry,
                             std::vector<DetachedDocument> *detached,
                             Remove &&remove) {
  // The removal lists the tree again, and `entry` with it.
  const auto gone = entry.full_path;
  auto removed = remove();
  if (!removed) {
    return removed;
  }
  for (const auto &document : documents_) {
    if (megatoy::files::within(document->source().file, gone)) {
      if (detached != nullptr) {
        detached->push_back({document->id(), document->source()});
      }
      set_source(*document, {});
    }
  }
  return removed;
}

bool PatchSession::delete_patch(const PatchEntry &entry,
                                std::vector<DetachedDocument> *detached) {
  return detaching(entry, detached,
                   [&] { return repository_->delete_patch(entry); });
}

std::optional<DeletedEntry>
PatchSession::trash_patch(const PatchEntry &entry,
                          std::vector<DetachedDocument> *detached) {
  return detaching(entry, detached,
                   [&] { return repository_->trash_patch(entry); });
}

void PatchSession::reattach(const std::vector<DetachedDocument> &detached) {
  for (const auto &shown : detached) {
    auto *document = find_document(shown.id);
    if (document != nullptr && document->source().file.empty()) {
      set_source(*document, shown.source);
      remember_disk_time(*document);
    }
  }
}

bool PatchSession::remove_copies(
    const std::vector<std::filesystem::path> &copies) {
  const bool removed = repository_->remove_copies(copies);
  for (const auto &document : documents_) {
    const auto &file = document->source().file;
    const bool copied =
        std::any_of(copies.begin(), copies.end(), [&](const auto &copy) {
          return megatoy::files::within(file, copy);
        });
    std::error_code ec;
    if (copied && !std::filesystem::exists(file, ec)) {
      set_source(*document, {});
    }
  }
  return removed;
}

bool PatchSession::can_move_patch(const PatchEntry &entry,
                                  const PatchEntry &destination) const {
  if (entry.is_directory &&
      preferences_.workspace_folder_is_protected(entry.full_path)) {
    return false;
  }
  return repository_->can_move_patch(entry, destination);
}

bool PatchSession::move_patch(const PatchEntry &entry,
                              const PatchEntry &destination) {
  return relocating(entry, destination.full_path / entry.full_path.filename(),
                    /*renamed=*/false, [&] {
                      return repository_->move_patch(entry, destination);
                    });
}

} // namespace patches
