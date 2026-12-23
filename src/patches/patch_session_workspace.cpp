#include "patch_session.hpp"

#include "core/status.hpp"
#include <algorithm>
#include <utility>

namespace patches {

void PatchSession::sync_workspace() {
  repository_->set_show_builtin_presets(preferences_.show_builtin_presets());
  repository_->sync_workspace();
  // A relabelled folder changes the relative path a file is known by.
  if (!active_document().source().file.empty()) {
    remember_last_patch();
  }
  absorb_nested_folders();
}

void PatchSession::absorb_nested_folders() {
  auto &workspace = preferences_.workspace();
  struct Nesting {
    std::filesystem::path inner;
    std::filesystem::path outer;
  };
  std::vector<Nesting> nestings;
  for (const auto &folder : workspace.folders()) {
    const auto *outer = workspace.enclosing(folder.path);
    if (outer != nullptr &&
        !preferences_.workspace_folder_is_protected(folder.path)) {
      nestings.push_back({folder.path, outer->path});
    }
  }
  if (nestings.empty()) {
    return;
  }

  // The preferences name files by the inner folders, so they are resolved
  // while those are still in the list. What no folder has stays relative.
  auto records = preferences_.open_patches();
  for (auto &record : records) {
    record.path = repository_->to_absolute_path(record.path).generic_string();
  }
  const auto last_patch =
      repository_->to_absolute_path(preferences_.last_patch_path());

  for (const auto &nesting : nestings) {
    // The outer folder takes the inner one's place in the list.
    const auto &folders = workspace.folders();
    const auto index_of = [&folders](const std::filesystem::path &path) {
      return static_cast<std::size_t>(std::find_if(folders.begin(),
                                                   folders.end(),
                                                   [&path](const auto &folder) {
                                                     return folder.path == path;
                                                   }) -
                                      folders.begin());
    };
    const auto inner_index = index_of(nesting.inner);
    const auto outer_index = index_of(nesting.outer);
    if (outer_index < folders.size() && inner_index < outer_index) {
      preferences_.reorder_workspace_folder(outer_index, inner_index);
    }
    preferences_.remove_workspace_folder(nesting.inner);
    megatoy::status::info("\"" + nesting.inner.filename().string() +
                          "\" is now part of \"" +
                          nesting.outer.filename().string() + "\".");
  }

  repository_->sync_workspace();

  std::vector<OpenPatchRecord> remapped;
  int active = -1;
  for (std::size_t i = 0; i < records.size(); ++i) {
    const std::filesystem::path path = records[i].path;
    if (!path.is_absolute()) {
      continue;
    }
    if (static_cast<int>(i) == preferences_.active_open_patch()) {
      active = static_cast<int>(remapped.size());
    }
    remapped.push_back({repository_->to_relative_path(path).generic_string(),
                        records[i].pinned});
  }
  preferences_.set_open_patches(std::move(remapped), active);
  if (last_patch.is_absolute()) {
    preferences_.set_last_patch_path(
        repository_->to_relative_path(last_patch).generic_string());
  }
}

} // namespace patches
