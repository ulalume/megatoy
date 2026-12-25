#pragma once

#include "folder_watcher.hpp"
#include "patch_document.hpp"
#include "patches/patch_files.hpp"
#include "patches/patch_metadata.hpp"
#include "save_result.hpp"
#include "workspace/workspace.hpp"
#include "ym2612/patch.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace patches {

class FilesystemPatchStorage;

struct PatchEntry {
  std::string name;
  std::string relative_path;
  std::filesystem::path full_path;
  std::string format;
  bool is_directory = false;
  /// A directory with nothing on disk but dotfiles.
  bool holds_nothing = false;
  /// For a workspace folder sharing its name with another: the folders above
  /// it that tell them apart, as "songs/".
  std::string telling_parents;
  std::vector<PatchEntry> children;

  /// What the folder keeps about a patch; null for none, and for a directory.
  std::shared_ptr<const PatchMetadata> metadata;

  // For bank formats (.mml, .dmf, .fur, .opm): which instrument in the file
  size_t instrument_index = 0;
  /// Of a bank or package: its file as it was when parsed.
  std::uintmax_t file_size = 0;
  std::filesystem::file_time_type modified{};

  /// The bank or package this is listed out of; empty for a file or folder.
  std::string source_relative_path;
  /// Which patch of a package: a version's uuid, or kCurrentItem.
  std::string container_item_id;
};

/// Banks and packages as they were listed, by relative path.
using ListedContainers = std::unordered_map<std::string, PatchEntry>;

inline constexpr const char *kCurrentItem = "__current__";

/// The part of an entry's path below the bank or package it is listed out of;
/// "" for a file or folder.
inline std::string item_of(const PatchEntry &entry) {
  return entry.source_relative_path.empty()
             ? std::string{}
             : entry.relative_path.substr(entry.source_relative_path.size() +
                                          1);
}

inline PatchSource source_of(const PatchEntry &entry) {
  return {entry.full_path, item_of(entry)};
}

/// Whether an entry is a folder, and not a bank or package, which opens like
/// one and is a file.
inline bool is_folder(const PatchEntry &entry) {
  return entry.is_directory && entry.format.empty();
}

/// The part of an entry's file name a rename changes: a folder's name is its
/// whole name, and only a file keeps an extension.
inline std::string renamable_name(const PatchEntry &entry) {
  return (is_folder(entry) ? entry.full_path.filename()
                           : entry.full_path.stem())
      .string();
}

/// Where an entry is once renamed to `name`.
inline std::filesystem::path renamed_path(const PatchEntry &entry,
                                          const std::string &name) {
  return entry.full_path.parent_path() /
         (is_folder(entry) ? name
                           : name + entry.full_path.extension().string());
}

/// The instrument icon an entry carries, or "" for none or for no entry.
inline std::string_view icon_of(const PatchEntry *entry) {
  return entry != nullptr && entry->metadata
             ? std::string_view(entry->metadata->icon)
             : std::string_view();
}

/// The workspace's folders, and the built-in presets after them, as one tree
/// of patches. sync_workspace() follows the workspace when it changes.
class PatchRepository {
public:
  explicit PatchRepository(
      const megatoy::workspace::Workspace &workspace,
      const std::filesystem::path &builtin_presets_dir = {},
      const std::filesystem::path &builtin_presets_metadata = {});
  ~PatchRepository();

  /// Rebuild the storage list if the workspace has changed since last call.
  /// Returns true when something changed.
  bool sync_workspace();

  void refresh();
  /// Has the next listing take over the banks and packages in `tree`, which a
  /// storage listed, but for those whose files have changed since.
  void reuse(std::vector<PatchEntry> tree);
  /// After a change on disk: list it, and have the host keep it.
  void changed();
  const std::vector<PatchEntry> &tree() const;
  std::uint64_t revision() const { return revision_; }

  /// The entry of just that item, or for a file alone the first one out of it.
  const PatchEntry *find_entry(const PatchSource &source) const;
  /// The same by relative path.
  const PatchEntry *find_entry(const std::string &relative_path) const;
  /// The entry listed at `path` itself, a workspace folder among them; not an
  /// instrument inside a bank, which shares its bank's path.
  const PatchEntry *find_by_full_path(const std::filesystem::path &path) const;

  bool load_patch(const PatchEntry &entry, ym2612::Patch &patch) const;
  bool has_directory_changed() const;
  /// True once something in the workspace's folders has changed outside
  /// megatoy and settled since this last returned true.
  bool take_outside_change();

  std::filesystem::path
  to_relative_path(const std::filesystem::path &path) const;
  std::filesystem::path
  to_absolute_path(const std::filesystem::path &path) const;
  /// The relative path of the entry `source` names, listed or not. A file no
  /// folder has goes by its own path, whichever patch of it is meant.
  std::string path_of(const PatchSource &source) const;

  bool update_patch_metadata(const std::string &relative_path,
                             const PatchMetadata &metadata);

  /// Save into `folder`, one of the workspace's. The file gets `metadata` as
  /// copy_patch_metadata() gives it, unless it is `source`, where that is from.
  SaveResult
  save_patch_in(const std::filesystem::path &folder, const ym2612::Patch &patch,
                const std::string &name, bool overwrite,
                std::string_view preferred_extension,
                const std::shared_ptr<const PatchMetadata> &metadata = nullptr,
                const std::filesystem::path &source = {});

  bool can_delete_patch(const PatchEntry &entry) const;
  bool can_rename_patch(const PatchEntry &entry) const;
  bool delete_patch(const PatchEntry &entry);
  bool rename_patch(const PatchEntry &entry, const std::string &new_stem);
  /// Moves stay inside one workspace folder: the storage that owns `entry`
  /// has to own `destination` too.
  bool can_move_patch(const PatchEntry &entry,
                      const PatchEntry &destination) const;
  bool move_patch(const PatchEntry &entry, const PatchEntry &destination);
  /// Copies go into a plain folder of a writable workspace folder, from
  /// anywhere: another workspace folder, the built-in presets or a bank.
  bool takes_copies(const PatchEntry &destination) const;
  bool can_copy_patch(const PatchEntry &entry,
                      const PatchEntry &destination) const;
  /// Copies `entry` into `destination`, under a name unused_copy_path() finds,
  /// and returns the copy's path. A patch from inside a bank or a package
  /// becomes a file of its own in `extension`.
  std::optional<std::filesystem::path> copy_patch(const PatchEntry &entry,
                                                  const PatchEntry &destination,
                                                  std::string_view extension);
  /// Copies files and folders from outside into `destination`, but only what
  /// a format reads, and returns the copies. `skipped` counts those left out
  /// for that or because they failed.
  std::vector<std::filesystem::path>
  copy_files_in(const std::vector<std::filesystem::path> &files,
                const PatchEntry &destination, std::size_t &skipped);
  /// Removes copies made by copy_patch or copy_files_in, files or folders,
  /// with their metadata.
  bool remove_copies(const std::vector<std::filesystem::path> &copies);
  /// Moves `entry` to the system's Trash, and returns what puts it back.
  /// Nothing when there is no Trash or it cannot go there.
  std::optional<DeletedEntry> trash_patch(const PatchEntry &entry);
  /// Puts a deleted entry back where it was, if nothing has taken its place.
  bool restore(const DeletedEntry &deleted);
  /// A relative path as the user sees it: starting with what its folder is
  /// listed as.
  std::string display_path(const std::string &relative) const;
  bool can_edit_metadata(const PatchEntry &entry) const;

  /// Give `file`, a patch megatoy just wrote as a copy, the metadata of the
  /// one it copies, without its hash and timestamps. Nothing outside the
  /// writable folders.
  void copy_patch_metadata(const std::shared_ptr<const PatchMetadata> &source,
                           const std::filesystem::path &file);

  /// The folders the tree mirrors, in the order it lists them.
  const megatoy::workspace::Workspace &workspace() const { return workspace_; }

  bool show_builtin_presets() const { return show_builtin_presets_; }
  void set_show_builtin_presets(bool show);

private:
  static constexpr const char *kBuiltinRootName = "presets";

  void rebuild_storages();
  void index_tree();
  /// The storage that lists `relative_path`, or null.
  FilesystemPatchStorage *storage_of(const std::string &relative_path) const;
  /// The writable storage `entry` has a file or folder of its own in, or
  /// null.
  const FilesystemPatchStorage *
  storage_to_change(const PatchEntry &entry) const;
  bool is_writable(const std::filesystem::path &folder) const;
  /// Has `change` alter the disk unseen by the watcher and, when it returns
  /// true, lists the outcome.
  bool change_disk(const std::function<bool()> &change);

  const megatoy::workspace::Workspace &workspace_;
  std::filesystem::path builtin_presets_directory_;
  std::filesystem::path builtin_presets_metadata_;

  std::vector<PatchEntry> tree_cache_;
  /// The files in tree_cache_ by path, the first in tree order kept for each.
  std::unordered_map<std::string, const PatchEntry *> by_file_;
  /// What the next listing need not parse again.
  ListedContainers listed_;
  std::vector<std::filesystem::path> watched_directories_;
  FolderWatcher folder_watcher_;
  /// When each of watched_directories_ last changed; none for a missing one.
  std::vector<std::optional<std::filesystem::file_time_type>> watched_times_;
  bool show_builtin_presets_ = true;
  std::uint64_t synced_revision_ = 0;
  std::uint64_t revision_ = 0;

  std::vector<std::unique_ptr<FilesystemPatchStorage>> storages_;
};

} // namespace patches
