#pragma once

// What a patch may be saved over, and what a save dialog is asked.

#include "formats/patch_io.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace patches {

/// Whether Save may write back to this file. Not to a bank, whose other
/// instruments would be lost; a .ginpkg only gains a version.
bool can_overwrite_in_place(const std::filesystem::path &path);

/// The save dialog's formats: each extension of `formats` once, `first`
/// leading so the dialog starts on it.
std::vector<formats::SaveFormatInfo>
save_dialog_formats(const std::vector<formats::SaveFormatInfo> &formats,
                    std::string_view first);

/// What a save dialog is asked: where it starts, the name it offers, and the
/// formats it lists, starting on `extension`.
struct SavePathRequest {
  std::filesystem::path start_directory;
  std::string stem;
  std::vector<formats::SaveFormatInfo> formats;
  std::string extension;
};

/// What the user answered. `path` is set only when one was chosen.
struct SavePathAnswer {
  enum class Status { Chosen, Cancelled, Failed };
  Status status = Status::Cancelled;
  std::filesystem::path path;
};

/// `path` as the save dialog returned it, given `fallback`'s extension when
/// its own is none of `formats`.
std::filesystem::path
with_save_extension(std::filesystem::path path,
                    const std::vector<formats::SaveFormatInfo> &formats,
                    std::string_view fallback);

} // namespace patches
