#include "document_disk_versions.hpp"

#include "formats/patch_loader.hpp"
#include "formats/ym2612_format_adapter.hpp"
#include "patches/filename_utils.hpp"
#include "patches/patch_write.hpp"
#include "platform/platform_config.hpp"
#include <algorithm>
#include <utility>

namespace patches {

std::optional<ym2612::Patch>
read_document_file(const PatchRepository &repository, const PatchEntry *entry,
                   const std::filesystem::path &path) {
  if (entry != nullptr) {
    ym2612::Patch patch;
    return repository.load_patch(*entry, patch) ? std::optional(patch)
                                                : std::nullopt;
  }
  if (!path.is_absolute()) {
    return std::nullopt;
  }
  auto loaded = formats::load_patch_from_file(path);
  if (loaded.status != formats::PatchLoadStatus::Success ||
      loaded.patches.empty()) {
    return std::nullopt;
  }
  return std::move(loaded.patches[0]);
}

void DocumentDiskVersions::remember(const PatchDocument &document) {
  if (document.path().empty()) {
    disk_times_.erase(document.id());
    return;
  }
  std::error_code error;
  const auto time = std::filesystem::last_write_time(
      repository_.to_absolute_path(document.path()), error);
  if (error) {
    disk_times_.erase(document.id());
    return;
  }
  disk_times_[document.id()] = time;
}

std::vector<DocumentDiskVersions::DiskVersion>
DocumentDiskVersions::take(const Documents &documents) {
  std::erase_if(disk_times_, [&documents](const auto &entry) {
    return std::none_of(documents.begin(), documents.end(),
                        [&entry](const auto &document) {
                          return document->id() == entry.first;
                        });
  });
  std::vector<DiskVersion> versions;
  for (const auto &document : documents) {
    const auto recorded = disk_times_.find(document->id());
    if (recorded == disk_times_.end()) {
      continue;
    }
    const auto absolute = repository_.to_absolute_path(document->path());
    std::error_code error;
    const auto time = std::filesystem::last_write_time(absolute, error);
    if (error || time == recorded->second) {
      continue;
    }
    recorded->second = time;

    const auto &selection = document->selection_path().empty()
                                ? document->path()
                                : document->selection_path();
    const auto *entry = repository_.find_entry(selection);
    const auto format = formats::adapter::format_for_extension(
        lowercase_extension(document->path()));
    const bool multi_patch =
        format && formats::adapter::is_multi_patch(*format);
    // An instrument picked from a bank outside the workspace cannot be found
    // again by its path.
    if (entry == nullptr && multi_patch) {
      continue;
    }
    auto patch = read_document_file(repository_, entry, document->path());
    if (!patch) {
      continue;
    }
    // Named as opening the file names it, so only a change in the file
    // itself tells it apart.
    if (!multi_patch) {
      patch->name = absolute.stem().string();
    }
    if (*patch != document->original_patch()) {
      versions.push_back({document->id(), std::move(*patch)});
    } else {
      document->set_disk_version(std::nullopt);
    }
  }
  return versions;
}

bool DocumentDiskVersions::outside_file_changed(
    const Documents &documents) const {
  for (const auto &document : documents) {
    const auto recorded = disk_times_.find(document->id());
    if (recorded == disk_times_.end() ||
        !std::filesystem::path(document->path()).is_absolute()) {
      continue;
    }
    std::error_code error;
    const auto time = std::filesystem::last_write_time(document->path(), error);
    if ((!error && time != recorded->second) ||
        file_missing(*document) != document->file_missing()) {
      return true;
    }
  }
  return false;
}

bool DocumentDiskVersions::file_missing(const PatchDocument &document) const {
  // In the browser only megatoy removes files.
  if (megatoy::platform::is_web() || !disk_times_.contains(document.id())) {
    return false;
  }
  const auto path = repository_.to_absolute_path(document.path());
  std::error_code error;
  return path.is_absolute() && !std::filesystem::exists(path, error) && !error;
}

} // namespace patches
