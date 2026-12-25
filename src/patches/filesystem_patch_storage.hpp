#pragma once

#include "patch_repository.hpp"
#include "patches/patch_metadata.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace patches {

/// The patches in `file` as PatchSource tells them apart, in the order they
/// are listed; none unless it is a bank or package.
std::vector<std::string> items_in(const std::filesystem::path &file);

/// One workspace folder, or that of the built-in presets, as a source of
/// patches.
class FilesystemPatchStorage {
public:
  /// `root_label` starts every relative path in it: not empty, and no other
  /// storage's. In a read-only folder, the user's own metadata can be kept in
  /// `metadata_overlay_file`, laid over the sidecars.
  FilesystemPatchStorage(std::filesystem::path root, std::string root_label,
                         bool writable,
                         std::filesystem::path metadata_overlay_file = {});

  const std::filesystem::path &root() const { return root_; }
  const std::string &root_label() const { return root_label_; }
  bool writable() const { return writable_; }
  bool can_edit_metadata() const { return writable_ || overlay_; }
  /// Whether `relative_path` is the folder's or that of something in it.
  bool owns(const std::string &relative_path) const;

  /// What the folder itself is listed as, in place of its label, and the
  /// folders above it to show beside that.
  void set_listed_as(std::string name, std::string parents) {
    listed_name_ = std::move(name);
    listed_parents_ = std::move(parents);
  }

  /// Takes the banks and packages whose files are as they were from `listed`.
  void append_entries(std::vector<PatchEntry> &tree,
                      ListedContainers *listed = nullptr) const;

  bool update_patch_metadata(const std::string &relative_path,
                             const PatchMetadata &metadata);
  /// Give `file`, a patch just written, the metadata `source` without its
  /// hash and timestamps. False when `file` is not in this writable folder.
  bool copy_metadata_to(const std::shared_ptr<const PatchMetadata> &source,
                        const std::filesystem::path &file);
  std::optional<std::filesystem::path>
  to_relative_path(const std::filesystem::path &path) const;
  std::optional<std::filesystem::path>
  to_absolute_path(const std::filesystem::path &path) const;

  /// How many banks and packages the scans so far had to parse.
  std::size_t containers_parsed() const { return containers_parsed_; }

  /// Runs once per regular file of a scan, before that file is classified or
  /// parsed; returning false abandons the rest of the scan.
  using ScanObserver = std::function<bool(const std::filesystem::path &)>;
  void set_scan_observer(ScanObserver observer) {
    scan_observer_ = std::move(observer);
  }

private:
  std::filesystem::path root_;
  std::string root_label_;
  bool writable_;
  std::string listed_name_;
  std::string listed_parents_;
  std::unique_ptr<MetadataOverlay> overlay_;
  mutable std::size_t containers_parsed_ = 0;
  ScanObserver scan_observer_;
  mutable bool scan_aborted_ = false;

  /// Appends what `directory` lists, and returns true when it holds nothing
  /// but dotfiles.
  bool scan_directory(const std::filesystem::path &directory,
                      std::vector<PatchEntry> &tree,
                      const std::string &relative_path,
                      ListedContainers *listed) const;
  /// Completes the entry of a file megatoy reads, but for its metadata. False
  /// for one it does not, or a bank or package without a patch.
  bool scan_file(PatchEntry &file, ListedContainers *listed) const;
  /// scan_file() for a bank or package.
  bool scan_container(PatchEntry &file, ListedContainers *listed) const;
  /// Reads the metadata of a patch, or of those in a bank or package.
  /// `sidecars` is of the file's folder; nothing when it has none.
  void load_metadata(PatchEntry &entry,
                     const std::optional<sidecar::Listing> &sidecars) const;

  /// What the overlay calls the patch at `relative_path`.
  std::string overlay_key(const std::string &relative_path) const {
    return relative_path.substr(root_label_.size() + 1);
  }
};

} // namespace patches
