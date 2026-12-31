#include "patch_repository.hpp"
#include "core/ascii.hpp"
#include "core/files.hpp"
#include "formats/ginpkg.hpp"
#include "formats/patch_io.hpp"
#include "patches/filename_utils.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/patch_entry_actions.hpp"
#include "platform/host.hpp"
#include "platform/system_text.hpp"
#include "ym2612/patch.hpp"
#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace patches {
namespace {

std::vector<std::optional<std::filesystem::file_time_type>>
directory_times(const std::vector<std::filesystem::path> &directories) {
  std::vector<std::optional<std::filesystem::file_time_type>> times;
  for (const auto &directory : directories) {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(directory, ec);
    times.push_back(ec ? std::nullopt : std::optional(time));
  }
  return times;
}

/// Moves the banks and packages out of `tree`.
void take_containers(std::vector<PatchEntry> &tree, ListedContainers &taken) {
  for (auto &entry : tree) {
    if (is_folder(entry)) {
      take_containers(entry.children, taken);
    } else if (entry.is_directory) {
      auto path = entry.relative_path;
      taken.insert_or_assign(std::move(path), std::move(entry));
    }
  }
}

} // namespace

PatchRepository::PatchRepository(
    const megatoy::workspace::Workspace &workspace,
    const std::filesystem::path &builtin_presets_dir,
    const std::filesystem::path &builtin_presets_metadata)
    : workspace_(workspace), builtin_presets_directory_(builtin_presets_dir),
      builtin_presets_metadata_(builtin_presets_metadata) {
  rebuild_storages();
  refresh();
}

PatchRepository::~PatchRepository() = default;

void PatchRepository::set_show_builtin_presets(bool show) {
  if (show == show_builtin_presets_) {
    return;
  }
  show_builtin_presets_ = show;
  rebuild_storages();
  refresh();
}

bool PatchRepository::sync_workspace() {
  if (synced_revision_ == workspace_.revision()) {
    return false;
  }
  rebuild_storages();
  refresh();
  return true;
}

void PatchRepository::rebuild_storages() {
  storages_.clear();
  watched_directories_.clear();

  // Root labels prefix every relative path in the tree, so they have to be
  // unique even when two folders share a basename.
  std::vector<std::string> used_labels;
  auto unique_label = [&used_labels](std::string base) {
    if (base.empty()) {
      base = "folder";
    }
    std::string candidate = base;
    for (int suffix = 2; std::find(used_labels.begin(), used_labels.end(),
                                   candidate) != used_labels.end();
         ++suffix) {
      candidate = base + " (" + std::to_string(suffix) + ")";
    }
    used_labels.push_back(candidate);
    return candidate;
  };

  // The presets label is reserved so a user folder called "presets" cannot
  // shadow the built-in one.
  used_labels.emplace_back(kBuiltinRootName);

  for (const auto &folder : workspace_.folders()) {
    if (folder.writable) {
      sidecar::migrate_folder(folder.path);
    }
    auto storage = std::make_unique<FilesystemPatchStorage>(
        folder.path, unique_label(folder.name), folder.writable);
    storage->set_listed_as(folder.name, workspace_.telling_parents(folder));
    storages_.push_back(std::move(storage));
    if (folder.available) {
      watched_directories_.push_back(folder.path);
    }
  }

  // The built-in presets ship with the app; only the user's folders change.
  folder_watcher_.watch(watched_directories_);

  if (show_builtin_presets_ && !builtin_presets_directory_.empty()) {
    // The sidecars the presets ship with are the base under the user's own.
    storages_.push_back(std::make_unique<FilesystemPatchStorage>(
        builtin_presets_directory_, kBuiltinRootName,
        /*writable=*/false, builtin_presets_metadata_));
    watched_directories_.push_back(builtin_presets_directory_);
  }

  synced_revision_ = workspace_.revision();
}

void PatchRepository::reuse(std::vector<PatchEntry> tree) {
  take_containers(tree, listed_);
}

void PatchRepository::refresh() {
  reuse(std::exchange(tree_cache_, {}));

  watched_times_ = directory_times(watched_directories_);

  for (const auto &storage : storages_) {
    storage->append_entries(tree_cache_, &listed_);
  }
  listed_.clear();
  index_tree();

  ++revision_;
}

void PatchRepository::index_tree() {
  by_file_.clear();
  const auto add = [this](const auto &self,
                          const std::vector<PatchEntry> &entries) -> void {
    for (const auto &entry : entries) {
      if (is_folder(entry)) {
        self(self, entry.children);
      } else {
        by_file_.emplace(entry.full_path.generic_string(), &entry);
      }
    }
  };
  add(add, tree_cache_);
}

const std::vector<PatchEntry> &PatchRepository::tree() const {
  return tree_cache_;
}

bool PatchRepository::load_patch(const PatchEntry &entry,
                                 ym2612::Patch &patch) const {
  if (entry.is_directory) {
    return false;
  }
  if (const auto &item = entry.container_item_id; !item.empty()) {
    auto found = formats::ginpkg::load_patch(
        entry.full_path, item == kCurrentItem ? std::string{} : item);
    if (!found) {
      return false;
    }
    patch = std::move(*found);
    if (patch.name.empty()) {
      patch.name = entry.full_path.stem().string();
    }
    return true;
  }
  auto result = formats::load_patch_from_file(entry.full_path);
  // A bank left with a single patch since it was listed gives that one.
  const auto index = result.patches.size() == 1 ? 0 : entry.instrument_index;
  if (index >= result.patches.size()) {
    std::cerr << "Error loading patch " << entry.full_path << std::endl;
    return false;
  }
  patch = std::move(result.patches[index]);
  return true;
}

bool PatchRepository::has_directory_changed() const {
  return watched_times_ != directory_times(watched_directories_);
}

bool PatchRepository::take_outside_change() {
  return folder_watcher_.take_settled_change();
}

SaveResult PatchRepository::save_patch_in(
    const std::filesystem::path &folder, const ym2612::Patch &patch,
    const std::string &name, bool overwrite,
    std::string_view preferred_extension,
    const std::shared_ptr<const PatchMetadata> &metadata,
    const std::filesystem::path &source) {
  const auto storage =
      std::find_if(storages_.begin(), storages_.end(),
                   [&](const auto &each) { return each->root() == folder; });
  if (storage == storages_.end() || !(*storage)->writable()) {
    return SaveResult::error("Failed to save patch");
  }
  auto written = patch;
  written.name = sanitize_filename(name.empty() ? "patch" : name);
  const auto target =
      folder / (written.name + (preferred_extension.empty()
                                    ? ".dmp"
                                    : megatoy::ascii::lower(
                                          std::string(preferred_extension))));
  std::error_code ec;
  if (!overwrite && std::filesystem::exists(target, ec)) {
    return SaveResult::duplicated();
  }
  if (!formats::write_patch(written, target, source)) {
    return SaveResult::error("Failed to save patch");
  }
  if (target != source) {
    copy_patch_metadata(metadata, target);
  }
  changed();
  return SaveResult::success(target);
}

namespace {

/// A bank's instrument or a package's version, which has no file of its own.
bool is_inside_file(const PatchEntry &entry) {
  return !entry.source_relative_path.empty();
}

} // namespace

FilesystemPatchStorage *
PatchRepository::storage_of(const std::string &relative_path) const {
  const auto storage =
      std::find_if(storages_.begin(), storages_.end(),
                   [&](const auto &each) { return each->owns(relative_path); });
  return storage == storages_.end() ? nullptr : storage->get();
}

const FilesystemPatchStorage *
PatchRepository::storage_to_change(const PatchEntry &entry) const {
  const auto *storage = storage_of(entry.relative_path);
  if (storage == nullptr || !storage->writable() || is_inside_file(entry)) {
    return nullptr;
  }
  const auto path = storage->to_absolute_path(entry.relative_path);
  return path && path->lexically_normal() == entry.full_path.lexically_normal()
             ? storage
             : nullptr;
}

bool PatchRepository::is_writable(const std::filesystem::path &folder) const {
  const auto *owner = workspace_.owner_of(folder);
  return owner != nullptr && owner->writable;
}

bool PatchRepository::change_disk(const std::function<bool()> &change) {
  const FolderWatcher::Pause pause(folder_watcher_);
  if (!change()) {
    return false;
  }
  changed();
  return true;
}

bool PatchRepository::can_rename_patch(const PatchEntry &entry) const {
  return storage_to_change(entry) != nullptr;
}

bool PatchRepository::can_delete_patch(const PatchEntry &entry) const {
  // A folder goes with everything in it, but the workspace folder itself is
  // only taken out of the workspace.
  const auto *storage = storage_to_change(entry);
  return storage != nullptr && entry.relative_path != storage->root_label();
}

bool PatchRepository::can_move_patch(const PatchEntry &entry,
                                     const PatchEntry &destination) const {
  std::error_code ec;
  return can_delete_patch(entry) && is_folder(destination) &&
         storage_to_change(destination) == storage_to_change(entry) &&
         std::filesystem::is_directory(destination.full_path, ec) &&
         !(destination.relative_path + "/")
              .starts_with(entry.relative_path + "/") &&
         std::filesystem::path(entry.relative_path)
                 .parent_path()
                 .generic_string() != destination.relative_path;
}

bool PatchRepository::rename_patch(const PatchEntry &entry,
                                   const std::string &new_stem) {
  return can_rename_patch(entry) && !new_stem.empty() &&
         sanitize_filename(new_stem) == new_stem && change_disk([&] {
           return move_with_sidecars(entry.full_path,
                                     renamed_path(entry, new_stem));
         });
}

bool PatchRepository::move_patch(const PatchEntry &entry,
                                 const PatchEntry &destination) {
  return can_move_patch(entry, destination) && change_disk([&] {
           return move_with_sidecars(entry.full_path,
                                     destination.full_path /
                                         entry.full_path.filename());
         });
}

bool PatchRepository::delete_patch(const PatchEntry &entry) {
  return can_delete_patch(entry) && change_disk([&] {
           std::error_code ec;
           return delete_with_sidecars(entry.full_path, ec);
         });
}

std::optional<DeletedEntry>
PatchRepository::trash_patch(const PatchEntry &entry) {
  std::optional<DeletedEntry> kept;
  if (can_delete_patch(entry)) {
    change_disk([&] {
      kept = trash_with_sidecars(entry.full_path);
      return kept.has_value();
    });
  }
  return kept;
}

bool PatchRepository::restore(const DeletedEntry &deleted) {
  if (!is_writable(deleted.path.parent_path()) || !patches::restore(deleted)) {
    return false;
  }
  changed();
  return true;
}

bool PatchRepository::takes_copies(const PatchEntry &destination) const {
  std::error_code ec;
  return is_folder(destination) && is_writable(destination.full_path) &&
         std::filesystem::is_directory(destination.full_path, ec);
}

bool PatchRepository::can_copy_patch(const PatchEntry &entry,
                                     const PatchEntry &destination) const {
  // A folder does not go inside itself.
  return takes_copies(destination) &&
         (is_inside_file(entry) ||
          !megatoy::files::within(destination.full_path, entry.full_path));
}

std::optional<std::filesystem::path>
PatchRepository::copy_patch(const PatchEntry &entry,
                            const PatchEntry &destination,
                            std::string_view extension) {
  if (!can_copy_patch(entry, destination)) {
    return std::nullopt;
  }

  std::filesystem::path target;
  if (is_inside_file(entry)) {
    ym2612::Patch patch;
    target = unused_copy_path(destination.full_path, entry_stem(entry),
                              std::string(extension));
    if (!load_patch(entry, patch)) {
      return std::nullopt;
    }
    patch.name = target.stem().string();
    if (!formats::write_patch(patch, target)) {
      return std::nullopt;
    }
  } else {
    target = copy_into(entry.full_path, destination.full_path);
    if (target.empty()) {
      return std::nullopt;
    }
  }
  // As the tree shows it, a read-only folder's own metadata laid over. A
  // folder's, bank's or package's is that of what is in it, copied with it.
  if (!entry.is_directory) {
    copy_patch_metadata(entry.metadata, target);
  }
  changed();
  return target;
}

std::vector<std::filesystem::path>
PatchRepository::copy_files_in(const std::vector<std::filesystem::path> &files,
                               const PatchEntry &destination,
                               std::size_t &skipped) {
  std::vector<std::filesystem::path> copies;
  for (const auto &file : files) {
    std::error_code ec;
    std::filesystem::path copy;
    if (!takes_copies(destination) ||
        megatoy::files::within(destination.full_path, file)) {
      // Nowhere to go, or into itself.
    } else if (std::filesystem::is_directory(file, ec)) {
      // Only what a format reads: the rest would sit in the folder unseen.
      copy = copy_readable_into(file, destination.full_path);
    } else if (formats::readable_format(file)) {
      copy = copy_into(file, destination.full_path);
    }
    if (!copy.empty()) {
      copies.push_back(std::move(copy));
    }
  }
  skipped = files.size() - copies.size();
  if (!copies.empty()) {
    changed();
  }
  return copies;
}

bool PatchRepository::remove_copies(
    const std::vector<std::filesystem::path> &copies) {
  const FolderWatcher::Pause pause(folder_watcher_);
  bool removed = true;
  for (const auto &copy : copies) {
    std::error_code ec;
    const bool writable = is_writable(copy.parent_path());
    if (writable) {
      delete_with_sidecars(copy, ec);
    }
    removed = removed && writable && !ec;
  }
  changed();
  return removed;
}

void PatchRepository::changed() {
  refresh();
  platform::host::files_written();
}

bool PatchRepository::can_edit_metadata(const PatchEntry &entry) const {
  const auto *storage = storage_of(entry.relative_path);
  return storage != nullptr && storage->can_edit_metadata();
}

std::filesystem::path
PatchRepository::to_relative_path(const std::filesystem::path &path) const {
  for (const auto &storage : storages_) {
    if (auto mapped = storage->to_relative_path(path)) {
      return *mapped;
    }
  }
  return path;
}

std::string PatchRepository::display_path(const std::string &relative) const {
  for (const auto &root : tree_cache_) {
    if (relative == root.relative_path ||
        relative.starts_with(root.relative_path + "/")) {
      return root.telling_parents + root.name +
             platform::composed(relative.substr(root.relative_path.size()));
    }
  }
  return platform::composed(relative);
}

std::filesystem::path
PatchRepository::to_absolute_path(const std::filesystem::path &path) const {
  const auto *storage = storage_of(path.generic_string());
  const auto mapped =
      storage != nullptr ? storage->to_absolute_path(path) : std::nullopt;
  // Unless one lists it, there is no folder to resolve against.
  return mapped.value_or(path);
}

std::string PatchRepository::path_of(const PatchSource &source) const {
  const auto file = to_relative_path(source.file);
  const bool in_file = !file.is_absolute() && !source.item.empty();
  return file.generic_string() + (in_file ? "/" + source.item : "");
}

bool PatchRepository::update_patch_metadata(const std::string &relative_path,
                                            const PatchMetadata &metadata) {
  auto *storage = storage_of(relative_path);
  if (storage == nullptr ||
      !storage->update_patch_metadata(relative_path, metadata)) {
    return false;
  }
  platform::host::files_written();
  return true;
}

void PatchRepository::copy_patch_metadata(
    const std::shared_ptr<const PatchMetadata> &source,
    const std::filesystem::path &file) {
  for (const auto &storage : storages_) {
    if (storage->copy_metadata_to(source, file)) {
      return;
    }
  }
}

namespace {

const PatchEntry *find_listed(const std::vector<PatchEntry> &entries,
                              const std::filesystem::path &path) {
  for (const auto &entry : entries) {
    if (entry.full_path == path && !is_inside_file(entry)) {
      return &entry;
    }
    if (entry.is_directory) {
      if (const auto *found = find_listed(entry.children, path)) {
        return found;
      }
    }
  }
  return nullptr;
}

} // namespace

const PatchEntry *
PatchRepository::find_by_full_path(const std::filesystem::path &path) const {
  return find_listed(tree(), path.lexically_normal());
}

const PatchEntry *PatchRepository::find_entry(const PatchSource &source) const {
  auto file = source.file.generic_string();
  auto item = source.item;
  auto found = by_file_.find(file);
  if (found == by_file_.end() && item.empty()) {
    // An item's own path goes on from that of its bank or package.
    const auto slash = file.rfind('/');
    if (slash == std::string::npos) {
      return nullptr;
    }
    item = file.substr(slash + 1);
    file.resize(slash);
    found = by_file_.find(file);
  }
  if (found == by_file_.end()) {
    return nullptr;
  }
  const auto &listed = *found->second;
  if (item.empty()) {
    return listed.is_directory ? &listed.children.front() : &listed;
  }
  const auto path = listed.relative_path + "/" + item;
  const auto child =
      std::ranges::find(listed.children, path, &PatchEntry::relative_path);
  return child == listed.children.end() ? nullptr : &*child;
}

const PatchEntry *
PatchRepository::find_entry(const std::string &relative_path) const {
  return find_entry(PatchSource{to_absolute_path(relative_path), {}});
}

} // namespace patches
