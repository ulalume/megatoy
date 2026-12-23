#pragma once

#include "patch_document.hpp"
#include "patch_repository.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace patches {

/// What `entry` holds, or without one the file at `path` when it is absolute,
/// as one outside the workspace is.
std::optional<ym2612::Patch>
read_document_file(const PatchRepository &repository, const PatchEntry *entry,
                   const std::filesystem::path &path);

/// Last observed writes and file contents for the open documents.
class DocumentDiskVersions {
public:
  using Documents = std::vector<std::unique_ptr<PatchDocument>>;

  struct DiskVersion {
    DocumentId document = 0;
    ym2612::Patch patch;
  };

  explicit DocumentDiskVersions(PatchRepository &repository)
      : repository_(repository) {}

  void remember(const PatchDocument &document);
  /// Report each write once, excluding the document's saved contents.
  std::vector<DiskVersion> take(const Documents &documents);
  bool outside_file_changed(const Documents &documents) const;
  /// Whether the file remembered for the document is no longer there.
  bool file_missing(const PatchDocument &document) const;

private:
  PatchRepository &repository_;
  std::map<DocumentId, std::filesystem::file_time_type> disk_times_;
};

} // namespace patches
