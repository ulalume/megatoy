#include "document_disk_versions.hpp"

#include "formats/patch_io.hpp"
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

namespace {

/// When the document's file was last written; none when it cannot be told.
std::optional<std::filesystem::file_time_type>
file_time(const PatchDocument &document) {
  std::error_code error;
  const auto time =
      std::filesystem::last_write_time(document.source().file, error);
  return error ? std::nullopt : std::optional(time);
}

/// Whether the file is no longer where megatoy last read or saved it.
bool is_file_missing(const PatchDocument &document) {
  // In the browser only megatoy removes files.
  if (megatoy::platform::is_web() || !document.disk_time() ||
      document.source().file.empty()) {
    return false;
  }
  std::error_code error;
  return !std::filesystem::exists(document.source().file, error) && !error;
}

} // namespace

void remember_disk_time(PatchDocument &document) {
  document.set_disk_time(file_time(document));
}

std::vector<DiskVersion> take_disk_versions(const PatchRepository &repository,
                                            const Documents &documents) {
  std::vector<DiskVersion> versions;
  for (const auto &document : documents) {
    document->set_file_missing(is_file_missing(*document));
    const auto time = file_time(*document);
    if (!document->disk_time() || !time || time == document->disk_time()) {
      continue;
    }
    document->set_disk_time(time);

    const auto &file = document->source().file;
    const auto *entry = repository.find_entry(document->source());
    const bool multi_patch = formats::holds_several_patches(file);
    // An instrument picked from a bank outside the workspace cannot be found
    // again by its path.
    if (entry == nullptr && multi_patch) {
      continue;
    }
    auto patch = read_document_file(repository, entry,
                                    repository.to_relative_path(file));
    if (!patch) {
      continue;
    }
    // Named as opening the file names it, so only a change in the file
    // itself tells it apart.
    if (!multi_patch) {
      patch->name = file.stem().string();
    }
    if (*patch != document->original_patch()) {
      versions.push_back({document->id(), std::move(*patch)});
    } else {
      document->set_disk_version(std::nullopt);
    }
  }
  return versions;
}

bool outside_file_changed(const PatchRepository &repository,
                          const Documents &documents) {
  return std::any_of(
      documents.begin(), documents.end(), [&](const auto &document) {
        if (!document->disk_time() ||
            !repository.to_relative_path(document->source().file)
                 .is_absolute()) {
          return false;
        }
        const auto time = file_time(*document);
        return (time && time != document->disk_time()) ||
               is_file_missing(*document) != document->file_missing();
      });
}

} // namespace patches
