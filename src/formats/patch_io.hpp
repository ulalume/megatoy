#pragma once

#include "ym2612/patch.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
#include <ym2612_format/format.hpp>

/// Patch files by the format their extension names.
namespace formats {

enum class PatchLoadStatus {
  Success,
  MultiInstrument,
  Failure,
};

struct PatchLoadResult {
  PatchLoadStatus status = PatchLoadStatus::Failure;
  std::vector<ym2612::Patch> patches;
  /// Why it failed, as the user is told.
  std::string message;
};

/// A patch without a name of its own takes the file's.
PatchLoadResult load_patch_from_file(const std::filesystem::path &path);

/// Writes `patch` over the file at `path`, which a failed write leaves as it
/// was. A .ginpkg gains a version instead. `source` is the file that `patch`
/// was opened from, if any: from one .fui to another goes what megatoy does not
/// know.
bool write_patch(const ym2612::Patch &patch, const std::filesystem::path &path,
                 const std::filesystem::path &source = {});

struct SaveFormatInfo {
  std::string extension;
  std::string label;

  /// How every choice of formats names it, as ".dmp (DefleMask Preset)".
  std::string display_name() const;
};

/// The formats offered to save in, in the order they are listed.
std::vector<SaveFormatInfo> save_formats();

/// The extension of `path`, lowercased, with the leading dot.
std::string lowercase_extension(const std::filesystem::path &path);

/// The format of `path`, if megatoy reads it.
std::optional<ym2612_format::Format>
readable_format(const std::filesystem::path &path);

/// Whether the format of `path` can hold several patches, so that the browser
/// opens the file like a folder. Known without reading the file.
bool holds_several_patches(const std::filesystem::path &path);

} // namespace formats
