#include "patches/filesystem_patch_storage.hpp"

#include "core/ascii.hpp"
#include "core/utc_time.hpp"
#include "formats/ginpkg.hpp"
#include "formats/patch_io.hpp"
#include "formats/ym2612_format_adapter.hpp"
#include "patches/import_pipeline.hpp"
#include "patches/persistent_parse_cache.hpp"
#include "platform/file_system.hpp"
#include <algorithm>
#include <system_error>
#include <utility>

namespace patches {

FilesystemPatchStorage::FilesystemPatchStorage(
    std::filesystem::path root, std::string root_label, bool writable,
    PersistentParseCache *persistent_cache,
    std::filesystem::path metadata_overlay_file)
    : root_(std::move(root)), root_label_(std::move(root_label)),
      writable_(writable), persistent_cache_(persistent_cache) {
  if (!writable_ && !metadata_overlay_file.empty()) {
    overlay_ =
        std::make_unique<MetadataOverlay>(std::move(metadata_overlay_file));
  }
}

bool FilesystemPatchStorage::owns(const std::string &relative_path) const {
  return relative_path == root_label_ ||
         relative_path.starts_with(root_label_ + "/");
}

void FilesystemPatchStorage::append_entries(
    std::vector<PatchEntry> &tree) const {
  seen_container_paths_.clear();
  scan_aborted_ = false;

  PatchEntry root_entry;
  root_entry.name = listed_name_.empty() ? root_label_ : listed_name_;
  root_entry.telling_parents = listed_parents_;
  root_entry.relative_path = root_label_;
  root_entry.full_path = root_;
  root_entry.is_directory = true;

  // An added folder is listed even when it is empty or missing, so the user
  // can see it is part of the workspace and remove it again.
  std::error_code ec;
  if (std::filesystem::is_directory(root_, ec)) {
    root_entry.holds_nothing =
        scan_directory(root_, root_entry.children, root_label_);
  }
  // An aborted walk never reached the rest of the tree, so its record of what
  // is still on disk is not one to evict from.
  for (auto it = parse_cache_.begin();
       !scan_aborted_ && it != parse_cache_.end();) {
    if (!seen_container_paths_.contains(it->first)) {
      it = parse_cache_.erase(it);
    } else {
      ++it;
    }
  }
  tree.push_back(std::move(root_entry));
}

bool FilesystemPatchStorage::update_patch_metadata(
    const std::string &relative_path, const PatchMetadata &metadata) {
  const auto absolute = to_absolute_path(relative_path);
  if (!can_edit_metadata() || !absolute) {
    return false;
  }
  const auto path = sidecar::path_for_patch(*absolute, root_);
  const auto base = path.empty() ? std::nullopt : sidecar::read(path);
  if (!base) {
    return false;
  }

  // Fields megatoy does not model are taken as they are now, and the hash
  // and creation time as first recorded.
  const auto existing = metadata_from_json(
      overlay_ ? overlay_->apply(overlay_key(relative_path), *base) : *base);
  PatchMetadata stored = metadata;
  stored.extra = existing.extra;
  if (!existing.hash.empty()) {
    stored.hash = existing.hash;
  }
  const auto now = megatoy::utc_timestamp();
  if (!existing.created_at.empty()) {
    stored.created_at = existing.created_at;
  } else if (stored.created_at.empty()) {
    stored.created_at = now;
  }
  stored.updated_at = now;

  const auto entry = metadata_to_json(stored);
  if (overlay_) {
    return overlay_->put(overlay_key(relative_path), entry, *base);
  }
  return sidecar::write(path, entry);
}

namespace {

/// The path of an instrument below the bank or package it is in; "" for a
/// file that is the patch itself.
std::string item_of(const PatchEntry &entry) {
  return entry.source_relative_path.empty()
             ? std::string{}
             : entry.relative_path.substr(entry.source_relative_path.size() +
                                          1);
}

/// What the browser lists in `file`, a bank or package; nothing when it
/// cannot be read. `warmed` holds what an import has read of it already.
std::vector<PatchEntry>
list_items(const PatchEntry &file,
           const import_pipeline::WarmedContainer *warmed = nullptr) {
  std::vector<PatchEntry> items;
  const auto add = [&](std::string name,
                       const std::string &item) -> PatchEntry & {
    auto &entry = items.emplace_back();
    entry.name = std::move(name);
    entry.relative_path = file.relative_path + "/" + item;
    entry.full_path = file.full_path;
    entry.format = file.format;
    entry.source_relative_path = file.relative_path;
    return entry;
  };

  const auto format = *formats::readable_format(file.full_path);
  if (format != ym2612_format::Format::Ginpkg) {
    const auto instruments =
        warmed ? warmed->instruments
               : formats::adapter::read_file(format, file.full_path);
    for (std::size_t index = 0; index < instruments.size(); ++index) {
      const auto number = std::to_string(index);
      auto name = instruments[index].name;
      if (name.empty()) {
        name = file.full_path.stem().string() + " " + number;
      }
      auto item = number + "_" + name;
      std::replace(item.begin(), item.end(), '/', '_');
      std::replace(item.begin(), item.end(), '\\', '_');
      add(std::move(name), item).instrument_index = index;
    }
    return items;
  }

  const auto package =
      warmed ? warmed->package : formats::ginpkg::load_package(file.full_path);
  const auto current =
      package ? formats::ginpkg::read_patch(package->current) : std::nullopt;
  if (!current) {
    return items;
  }
  add(current->name.empty() ? "Latest" : current->name + " (Latest)", "latest")
      .container_item_id = kCurrentItem;
  for (auto version = package->versions.rbegin();
       version != package->versions.rend(); ++version) {
    auto name =
        version->comment.empty() ? version->timestamp : version->comment;
    const auto patch = formats::ginpkg::read_patch(version->snapshot);
    if (patch && !patch->name.empty()) {
      name += " — " + patch->name;
    }
    add(std::move(name), "version_" + version->uuid).container_item_id =
        version->uuid;
  }
  return items;
}

} // namespace

bool FilesystemPatchStorage::copy_metadata_to(
    const std::optional<PatchMetadata> &source,
    const std::filesystem::path &file) {
  if (!writable_ || !to_relative_path(file)) {
    return false;
  }
  PatchMetadata copied = source.value_or(PatchMetadata{});
  copied.hash.clear();
  copied.created_at.clear();
  copied.updated_at.clear();
  auto entry = metadata_to_json(copied);
  if (!holds_nothing_of_note(entry)) {
    const auto now = megatoy::utc_timestamp();
    entry["created_at"] = now;
    entry["updated_at"] = now;
  }

  // In a bank or package, the patch just written is the first.
  std::string item;
  if (formats::holds_several_patches(file)) {
    PatchEntry container;
    container.full_path = file;
    if (const auto items = list_items(container); !items.empty()) {
      item = items.front().relative_path.substr(1);
    }
  }
  return sidecar::write(sidecar::path_for(file, item), entry);
}

std::optional<std::filesystem::path> FilesystemPatchStorage::to_relative_path(
    const std::filesystem::path &path) const {
  const auto relative = path.lexically_relative(root_);
  if (relative.empty() || relative.native()[0] == '.') {
    return std::nullopt;
  }
  return std::filesystem::path(root_label_) / relative;
}

std::optional<std::filesystem::path> FilesystemPatchStorage::to_absolute_path(
    const std::filesystem::path &path) const {
  const auto relative = path.generic_string();
  if (relative == root_label_) {
    return root_;
  }
  if (!owns(relative) || relative.size() == root_label_.size() + 1) {
    return std::nullopt;
  }
  return root_ / relative.substr(root_label_.size() + 1);
}

namespace {

/// Whether the link at `link` leads to one of the folders it lies in, from
/// `root` down.
bool leads_back(const std::filesystem::path &link,
                const std::filesystem::path &root) {
  auto folder = link;
  while (folder != root && folder.has_relative_path()) {
    folder = folder.parent_path();
    std::error_code ec;
    if (std::filesystem::equivalent(link, folder, ec) && !ec) {
      return true;
    }
  }
  return false;
}

/// A folder's contents by name, ignoring case, but for "user" at the top and
/// "presets" at the bottom.
void sort_as_listed(std::vector<platform::DirectoryEntry> &entries) {
  const auto place = [](const platform::DirectoryEntry &entry) {
    auto name = entry.path.filename().string();
    const int rank = name == "user" ? 0 : name == "presets" ? 2 : 1;
    return std::pair(rank, megatoy::ascii::lower(std::move(name)));
  };
  std::sort(entries.begin(), entries.end(),
            [&](const auto &a, const auto &b) { return place(a) < place(b); });
}

} // namespace

bool FilesystemPatchStorage::scan_directory(
    const std::filesystem::path &directory, std::vector<PatchEntry> &tree,
    const std::string &relative_path) const {
  auto entries = platform::read_directory(directory);
  sort_as_listed(entries);
  const bool sidecars_here =
      std::any_of(entries.begin(), entries.end(), [](const auto &entry) {
        return entry.is_directory &&
               entry.path.filename() == sidecar::kDirectory;
      });

  bool holds_nothing = true;
  for (const auto &found : entries) {
    PatchEntry entry;
    entry.name = found.path.filename().string();
    if (entry.name.starts_with(".")) {
      continue;
    }
    holds_nothing = false;
    entry.full_path = found.path;
    entry.relative_path = relative_path + "/" + entry.name;

    if (found.is_directory) {
      if (found.is_symlink && leads_back(found.path, root_)) {
        continue;
      }
      entry.is_directory = true;
      entry.holds_nothing =
          scan_directory(found.path, entry.children, entry.relative_path);
      // An empty folder is kept so a new one can be seen; one holding only
      // files megatoy does not read is not.
      if (!entry.children.empty() || entry.holds_nothing) {
        tree.push_back(std::move(entry));
      }
    } else if (found.is_regular_file) {
      scan_aborted_ = scan_observer_ && !scan_observer_(found.path);
      if (!scan_aborted_ && scan_file(entry)) {
        load_metadata(entry, sidecars_here);
        tree.push_back(std::move(entry));
      }
    }
    if (scan_aborted_) {
      return false;
    }
  }
  return holds_nothing;
}

bool FilesystemPatchStorage::scan_file(PatchEntry &file) const {
  const auto format = formats::readable_format(file.full_path);
  if (!format) {
    return false;
  }
  file.name = file.full_path.stem().string();
  file.format = ym2612_format::format_to_extension(*format);
  file.is_directory = formats::holds_several_patches(file.full_path);
  return !file.is_directory || scan_container(file);
}

bool FilesystemPatchStorage::scan_container(PatchEntry &file) const {
  std::error_code ec;
  const auto path =
      std::filesystem::absolute(file.full_path, ec).lexically_normal();
  seen_container_paths_.insert(path);

  std::error_code size_error;
  std::error_code time_error;
  const auto size = std::filesystem::file_size(path, size_error);
  const auto modified = std::filesystem::last_write_time(path, time_error);
  const bool has_identity = !size_error && !time_error;
  const auto cached = parse_cache_.find(path);
  if (cached != parse_cache_.end()) {
    if (has_identity && cached->second.file_size == size &&
        cached->second.modified == modified) {
      file = cached->second.subtree;
      return true;
    }
    parse_cache_.erase(cached);
  }

  const auto warmed = import_pipeline::take_warmed_container(path);
  if (!warmed && has_identity && persistent_cache_) {
    if (auto persistent =
            persistent_cache_->lookup(path, size, modified, root_label_)) {
      file = std::move(*persistent);
      parse_cache_.insert_or_assign(path,
                                    ParseCacheEntry{size, modified, file});
      return true;
    }
  }
  if (!warmed) {
    ++container_parse_count_;
  }
  file.children = list_items(file, warmed.get());
  if (file.children.empty()) {
    return false;
  }
  if (has_identity) {
    parse_cache_.insert_or_assign(path, ParseCacheEntry{size, modified, file});
    if (persistent_cache_) {
      persistent_cache_->store(path, size, modified, root_label_, file);
    }
  }
  return true;
}

void FilesystemPatchStorage::load_metadata(PatchEntry &entry,
                                           bool sidecars_here) const {
  for (auto &child : entry.children) {
    load_metadata(child, sidecars_here);
  }
  if (entry.is_directory || (!sidecars_here && !overlay_)) {
    return;
  }
  auto json = sidecar::read(
      sidecars_here ? sidecar::path_for(entry.full_path, item_of(entry))
                    : std::filesystem::path{});
  if (json && overlay_) {
    json = overlay_->apply(overlay_key(entry.relative_path), std::move(*json));
  }
  if (json && !json->empty()) {
    entry.metadata = metadata_from_json(*json);
  }
}

} // namespace patches
