#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace megatoy::workspace {

/// A folder the user has added to the workspace.
struct Folder {
  std::filesystem::path path;
  std::string name; ///< Display name; defaults to the directory name.
  /// False when the directory is gone -- an unplugged drive, a renamed
  /// folder. Such folders stay in the list so the user does not lose their
  /// workspace over a temporary absence.
  bool available = false;
  bool writable = false;
};

/// The folders the user keeps patches in, in the order the library lists them.
/// Without the built-in presets, whose path changes with the app's.
class Workspace {
public:
  const std::vector<Folder> &folders() const { return folders_; }
  bool empty() const { return folders_.empty(); }

  /// Adds a folder. False if it is not a directory, or is registered already,
  /// itself or a folder above it, compared by resolved path. Folders registered
  /// inside it stay; folding them in is the caller's.
  bool add(const std::filesystem::path &path);

  /**
   * The folders above `folder` that tell it from others with the same name,
   * as few as it takes, each followed by a slash: "songs/". Empty when no
   * other folder has its name.
   */
  std::string telling_parents(const Folder &folder) const;
  /// What `folder` is called on one line: "songs/patches".
  std::string display_name(const Folder &folder) const;

  /// The outermost registered folder `path` lies strictly inside, if any.
  const Folder *enclosing(const std::filesystem::path &path) const;
  /// The registered folders lying strictly inside `path`.
  std::vector<const Folder *>
  enclosed_by(const std::filesystem::path &path) const;

  bool remove(const std::filesystem::path &path);

  /// Move the folder at `from` to index `to`, keeping the rest in order.
  bool reorder(std::size_t from, std::size_t to);

  /// The folder registered at exactly this path, if any.
  const Folder *find(const std::filesystem::path &path) const;
  bool contains(const std::filesystem::path &path) const {
    return find(path) != nullptr;
  }

  /**
   * Point a registered folder at its new location after it was renamed on
   * disk, keeping its place in the list. `from` must be a path taken from
   * folders(): once the directory is gone its old path can no longer be
   * resolved the same way, so it is not re-normalised here.
   */
  bool rename(const std::filesystem::path &from,
              const std::filesystem::path &to);

  /// The folder `path` is or lies in, if any.
  const Folder *owner_of(const std::filesystem::path &path) const;

  /**
   * Where a brand new patch is saved: the first writable folder. Returns
   * nullopt when the workspace is empty or entirely read-only, in which case
   * the caller should ask the user.
   */
  std::optional<std::filesystem::path> default_save_folder() const;

  /**
   * Replace the whole list, e.g. when loading preferences. Unlike add(),
   * folders that are currently missing are kept and flagged unavailable.
   */
  void set_paths(const std::vector<std::filesystem::path> &paths);
  std::vector<std::filesystem::path> paths() const;

  /// Re-check which folders still exist and are writable.
  /// Returns true when any availability state changed.
  bool refresh();

  /// Bumped whenever the folder set changes, so observers can rebuild.
  std::uint64_t revision() const { return revision_; }

private:
  std::vector<Folder> folders_;
  std::uint64_t revision_ = 0;
};

} // namespace megatoy::workspace
