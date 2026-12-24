#include "patches/patch_files.hpp"

#include "core/files.hpp"
#include "formats/patch_io.hpp"
#include "patches/filename_utils.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/patch_metadata.hpp"
#include "platform/trash.hpp"

#include <algorithm>
#include <utility>

namespace patches {
namespace {

namespace fs = std::filesystem;

/// Calls `visit` with each file in `folder` and the folders inside it, past
/// hidden ones: the metadata's, and the system's such as .DS_Store. Stops
/// when `visit` returns false, and then returns false.
template <typename Visit>
bool for_each_visible_file(const fs::path &folder, Visit &&visit) {
  std::error_code ec;
  for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end;
       it.increment(ec)) {
    if (it->path().filename().string().starts_with(".")) {
      if (it->is_directory(ec)) {
        it.disable_recursion_pending();
      }
      continue;
    }
    if (it->is_regular_file(ec) && !visit(it->path())) {
      return false;
    }
  }
  return true;
}

/// The files Windows leaves in folders, unseen there.
bool is_system_file(const fs::path &file) {
  const auto name = file.filename().string();
  return equals_case_insensitive(name, "Thumbs.db") ||
         equals_case_insensitive(name, "desktop.ini");
}

bool restore_from_trash(const DeletedEntry &deleted) {
  std::error_code ec;
  // Put back already, as the Finder does, it needs only its sidecars.
  const bool there = fs::exists(deleted.path, ec);
  if (there ? fs::exists(deleted.trashed, ec)
            : !platform::trash::put_back(deleted.trashed, deleted.path)) {
    return false;
  }
  // The file is back whether or not its metadata can follow.
  for (const auto &sidecar : deleted.trashed_sidecars) {
    if (!fs::exists(sidecar.path, ec)) {
      fs::create_directories(sidecar.path.parent_path(), ec);
      platform::trash::put_back(sidecar.in_trash, sidecar.path);
    }
  }
  return true;
}

/// What items_in() a file gives before it is called `to`; nothing when it
/// keeps its name.
std::vector<std::string> items_to_rename(const fs::path &file,
                                         const fs::path &to) {
  return file.stem() == to.stem() ? std::vector<std::string>{} : items_in(file);
}

/// Has the sidecars of `file`, still under the names in `items`, follow the
/// instruments that are called after it.
void rename_items(const std::vector<std::string> &items, const fs::path &file) {
  if (items.empty()) {
    return;
  }
  const auto now = items_in(file);
  for (std::size_t i = 0; i < std::min(items.size(), now.size()); ++i) {
    if (items[i] != now[i]) {
      std::error_code ec;
      fs::rename(sidecar::path_for(file, items[i]),
                 sidecar::path_for(file, now[i]), ec);
    }
  }
}

} // namespace

bool move_with_sidecars(const fs::path &from, const fs::path &to) {
  if (from == to) {
    return true;
  }
  const auto items = items_to_rename(from, to);
  std::error_code ec;
  // Where case is ignored, a name in another case is the file itself.
  if (fs::exists(to, ec) && !(from.parent_path() == to.parent_path() &&
                              fs::equivalent(from, to, ec))) {
    return false;
  }
  if (!ec) {
    fs::rename(from, to, ec);
  }
  if (ec) {
    return false;
  }
  if (fs::is_regular_file(to, ec) && !sidecar::move(from, to)) {
    fs::rename(to, from, ec);
    return false;
  }
  rename_items(items, to);
  return true;
}

bool delete_with_sidecars(const fs::path &path, std::error_code &ec) {
  if (fs::is_directory(path, ec)) {
    return fs::remove_all(path, ec) > 0 && !ec;
  }
  if (!fs::remove(path, ec) || ec) {
    return false;
  }
  sidecar::remove(path);
  return true;
}

fs::path unused_copy_path(const fs::path &folder, const std::string &stem,
                          const std::string &extension) {
  std::vector<std::string> taken;
  std::error_code ec;
  for (const auto &item : fs::directory_iterator(folder, ec)) {
    const auto name = item.path().filename();
    if (extension.empty()) {
      taken.push_back(name.string());
    } else if (equals_case_insensitive(name.extension().string(), extension)) {
      taken.push_back(name.stem().string());
    }
  }
  const std::string free_stem =
      unused_folder_name(taken, stem) == stem
          ? stem
          : unused_folder_name(taken, duplicate_stem(stem));
  return folder / (free_stem + extension);
}

fs::path copy_into(const fs::path &source, const fs::path &folder) {
  std::error_code ec;
  if (!fs::is_directory(source, ec)) {
    const auto target = unused_copy_path(folder, source.stem().string(),
                                         source.extension().string());
    if (!fs::copy_file(source, target, ec) || ec) {
      return {};
    }
    sidecar::copy(source, target);
    rename_items(items_to_rename(source, target), target);
    return target;
  }
  const auto target = unused_copy_path(folder, source.filename().string(), "");
  fs::copy(source, target, fs::copy_options::recursive, ec);
  if (ec) {
    fs::remove_all(target, ec);
    return {};
  }
  return target;
}

fs::path copy_readable_into(const fs::path &source, const fs::path &folder) {
  const auto target = unused_copy_path(folder, source.filename().string(), "");
  bool copied = false;
  for_each_visible_file(source, [&](const fs::path &file) {
    if (formats::readable_format(file)) {
      const auto copy = target / file.lexically_relative(source);
      std::error_code ec;
      fs::create_directories(copy.parent_path(), ec);
      if (!ec && fs::copy_file(file, copy, ec) && !ec) {
        sidecar::copy(file, copy);
        copied = true;
      }
    }
    return true;
  });
  if (!copied) {
    std::error_code ec;
    fs::remove_all(target, ec);
    return {};
  }
  return target;
}

std::optional<std::size_t> unlisted_files(const fs::path &folder,
                                          std::size_t limit) {
  std::size_t seen = 0;
  std::size_t unlisted = 0;
  const bool all_seen = for_each_visible_file(folder, [&](const auto &file) {
    if (!formats::readable_format(file) && !is_system_file(file)) {
      ++unlisted;
    }
    return ++seen < limit;
  });
  return all_seen ? std::optional(unlisted) : std::nullopt;
}

std::optional<DeletedEntry> keep_for_restore(const fs::path &path,
                                             std::uintmax_t limit) {
  DeletedEntry kept;
  kept.path = path;
  std::error_code ec;
  std::vector<fs::path> files;
  if (fs::is_directory(path, ec)) {
    kept.is_directory = true;
    for (fs::recursive_directory_iterator it(path, ec), end; !ec && it != end;
         it.increment(ec)) {
      (it->is_directory(ec) ? kept.folders : files).push_back(it->path());
    }
  } else {
    files = sidecar::files_of(path);
    files.insert(files.begin(), path);
  }
  if (ec) {
    return std::nullopt;
  }

  // Sized up first, so a folder too large to keep is not read at all.
  std::uintmax_t total = 0;
  for (const auto &file : files) {
    const auto size = fs::file_size(file, ec);
    if (ec || (total += size) > limit) {
      return std::nullopt;
    }
  }
  for (const auto &file : files) {
    auto bytes = megatoy::files::read_bytes(file);
    if (!bytes) {
      return std::nullopt;
    }
    kept.files.push_back({file, std::move(*bytes)});
  }
  return kept;
}

std::optional<DeletedEntry> trash_with_sidecars(const fs::path &path) {
  DeletedEntry kept;
  kept.path = path;
  std::error_code ec;
  kept.is_directory = fs::is_directory(path, ec);
  auto trashed = platform::trash::move_to_trash(path);
  if (!trashed) {
    return std::nullopt;
  }
  kept.trashed = std::move(*trashed);
  // Sidecars that cannot follow stay where they are, still the file's.
  if (!kept.is_directory) {
    for (auto &root : sidecar::roots_of(path)) {
      if (auto in_trash = platform::trash::move_to_trash(root);
          in_trash && !in_trash->empty()) {
        kept.trashed_sidecars.push_back(
            {std::move(root), std::move(*in_trash)});
      }
    }
    sidecar::prune_folders_of(path);
  }
  return kept;
}

bool restore(const DeletedEntry &deleted) {
  std::error_code ec;
  if (!fs::is_directory(deleted.path.parent_path(), ec)) {
    return false;
  }
  if (!deleted.trashed.empty()) {
    return restore_from_trash(deleted);
  }
  if (fs::exists(deleted.path, ec)) {
    return false;
  }
  ec.clear();
  if (deleted.is_directory) {
    fs::create_directories(deleted.path, ec);
  }
  for (const auto &folder : deleted.folders) {
    if (!ec) {
      fs::create_directories(folder, ec);
    }
  }
  bool written = !ec;
  for (const auto &file : deleted.files) {
    if (!written) {
      break;
    }
    // The folder of a file's sidecar may have gone with it.
    fs::create_directories(file.path.parent_path(), ec);
    written = megatoy::files::write_bytes(file.path, file.bytes);
  }
  if (!written) {
    fs::remove_all(deleted.path, ec);
  }
  return written;
}

} // namespace patches
