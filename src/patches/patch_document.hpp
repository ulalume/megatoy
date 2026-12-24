#pragma once

#include "platform/system_text.hpp"
#include "ym2612/patch.hpp"
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace patches {

using DocumentId = std::uint32_t;

/// The place on disk a patch is read from.
struct PatchSource {
  /// Absolute and lexically normal; empty for an untitled patch.
  std::filesystem::path file;
  /// Which patch of the file: the part of its Library path below the file's,
  /// as "3_name" in a bank and "latest" or "version_<uuid>" in a package. Empty
  /// for the file itself.
  std::string item;

  bool operator==(const PatchSource &) const = default;
};

/// One patch open in the editor: its contents, the contents it was loaded or
/// last saved with, and where it came from.
class PatchDocument {
public:
  struct Snapshot {
    ym2612::Patch original_patch;
    ym2612::Patch patch;
    PatchSource source;
    bool operator==(const Snapshot &other) const {
      return patch == other.patch && source == other.source;
    }
  };

  explicit PatchDocument(DocumentId id) : id_(id) {}

  DocumentId id() const { return id_; }

  ym2612::Patch &patch() { return patch_; }
  const ym2612::Patch &patch() const { return patch_; }
  const ym2612::Patch &original_patch() const { return original_patch_; }

  bool is_modified() const {
    return file_missing_ || original_patch_ != patch_;
  }
  void mark_as_clean() {
    set_original_patch(patch_);
    file_missing_ = false;
  }
  /// Its file was there and has been removed outside megatoy.
  bool file_missing() const { return file_missing_; }
  void set_file_missing(bool missing) { file_missing_ = missing; }
  /// Take `patch` as what the file holds, leaving the contents as they are.
  void set_original_patch(const ym2612::Patch &patch) {
    original_patch_ = patch;
    disk_version_.reset();
  }
  /// What another program wrote to the file since, while the user has yet to
  /// choose between it and unsaved changes.
  const std::optional<ym2612::Patch> &disk_version() const {
    return disk_version_;
  }
  void set_disk_version(std::optional<ym2612::Patch> patch) {
    disk_version_ = std::move(patch);
  }

  const PatchSource &source() const { return source_; }
  /// PatchSession's to call, which keeps the preferences in step.
  void set_source(PatchSource source) { source_ = std::move(source); }
  /// When the file was last written, as megatoy last read or saved it; none
  /// without a file.
  const std::optional<std::filesystem::file_time_type> &disk_time() const {
    return disk_time_;
  }
  void set_disk_time(std::optional<std::filesystem::file_time_type> time) {
    disk_time_ = time;
  }

  /// False while the document is a preview that the next one opened in its
  /// place replaces.
  bool pinned() const { return pinned_; }
  void set_pinned(bool pinned) { pinned_ = pinned; }

  /// Name the patch after its file, in both the contents and the clean copy,
  /// so taking the name from the file does not count as an edit.
  void set_file_identity(const std::filesystem::path &path) {
    patch_.name = original_patch_.name = path.stem().string();
  }

  Snapshot capture_snapshot() const {
    return {original_patch_, patch_, source_};
  }
  /// Contents only; the source is restored through the session.
  void restore_contents(const Snapshot &snapshot) {
    patch_ = snapshot.patch;
    original_patch_ = snapshot.original_patch;
  }

private:
  DocumentId id_;
  ym2612::Patch patch_;
  ym2612::Patch original_patch_;
  std::optional<ym2612::Patch> disk_version_;
  PatchSource source_;
  std::optional<std::filesystem::file_time_type> disk_time_;
  bool pinned_ = true;
  bool file_missing_ = false;
};

/// What a document is called on its tab: the patch's name, which is its
/// file's own for a single-patch file and the instrument's inside a bank.
inline std::string document_label(const patches::PatchDocument &document) {
  if (!document.patch().name.empty()) {
    return platform::composed(document.patch().name);
  }
  const auto &file = document.source().file;
  return file.empty() ? "Untitled" : platform::composed(file.stem().string());
}

} // namespace patches
