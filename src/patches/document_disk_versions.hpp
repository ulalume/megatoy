#pragma once

#include "patch_document.hpp"
#include "patch_repository.hpp"
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace patches {

/// What `entry` holds, or without one the file at `path` when it is absolute,
/// as one outside the workspace is.
std::optional<ym2612::Patch>
read_document_file(const PatchRepository &repository, const PatchEntry *entry,
                   const std::filesystem::path &path);

/// What another program wrote to a document's file.
struct DiskVersion {
  DocumentId document = 0;
  ym2612::Patch patch;
};

using Documents = std::vector<std::unique_ptr<PatchDocument>>;

/// Take the file's present time as the one megatoy read or saved it at.
void remember_disk_time(PatchDocument &document);
/// The writes since the last call or remember_disk_time(), but for those that
/// left the document's saved contents. Also marks the documents whose file is
/// gone.
std::vector<DiskVersion> take_disk_versions(const PatchRepository &repository,
                                            const Documents &documents);
/// Whether a file no folder of the repository has changed since then.
bool outside_file_changed(const PatchRepository &repository,
                          const Documents &documents);

} // namespace patches
