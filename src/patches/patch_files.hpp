#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

/// What is done to patch files and folders on disk. A file's sidecars go with
/// it; a folder's are inside it.
namespace patches {

/// Renames or moves `from` to `to`, unless something else is there. Leaves
/// both where they were when the sidecars cannot follow.
bool move_with_sidecars(const std::filesystem::path &from,
                        const std::filesystem::path &to);

/// Whether anything was deleted, and all of it.
bool delete_with_sidecars(const std::filesystem::path &path,
                          std::error_code &ec);

/// `stem` + `extension` in `folder`, or the first of "<stem> copy",
/// "<stem> copy 2", ... that the folder does not have yet, ignoring case as
/// some filesystems do.
std::filesystem::path unused_copy_path(const std::filesystem::path &folder,
                                       const std::string &stem,
                                       const std::string &extension);

/// Copies a file or folder into `folder` under a name free there, and returns
/// the copy's path, empty when it failed.
std::filesystem::path copy_into(const std::filesystem::path &source,
                                const std::filesystem::path &folder);

/// The same for a folder, but only the files in it a format reads. Empty when
/// there are none.
std::filesystem::path copy_readable_into(const std::filesystem::path &source,
                                         const std::filesystem::path &folder);

/// How many files in `folder` the Library does not list: neither patches nor
/// hidden files such as the metadata or the system's own. Nothing when it
/// holds `limit` files or more, which are not all looked at.
std::optional<std::size_t> unlisted_files(const std::filesystem::path &folder,
                                          std::size_t limit = 10000);

/// A patch file or a folder as it stood before it was deleted, with the
/// metadata that went with it, to put back.
struct DeletedEntry {
  struct File {
    std::filesystem::path path;
    std::vector<std::uint8_t> bytes;
  };
  std::filesystem::path path;
  bool is_directory = false;
  /// Something put in the system's Trash, and where the Trash keeps it.
  struct Trashed {
    std::filesystem::path path;
    std::filesystem::path in_trash;
  };
  /// Where the system's Trash keeps it, when it went there.
  std::filesystem::path trashed;
  /// A file's sidecars that went to the Trash with it.
  std::vector<Trashed> trashed_sidecars;
  /// A folder's folders, its empty ones among them.
  std::vector<std::filesystem::path> folders;
  /// The file itself, or the folder's files, with their sidecars.
  std::vector<File> files;
};

/// What is at `path`, read before deleting it. Nothing when it holds more
/// than `limit` bytes.
std::optional<DeletedEntry> keep_for_restore(const std::filesystem::path &path,
                                             std::uintmax_t limit = 64u << 20);

/// Moves `path` to the system's Trash, and returns what puts it back. Nothing
/// when it cannot go there.
std::optional<DeletedEntry>
trash_with_sidecars(const std::filesystem::path &path);

/// Puts a deleted entry back where it was, if nothing has taken its place.
bool restore(const DeletedEntry &deleted);

} // namespace patches
