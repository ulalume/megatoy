#include "formats/patch_io.hpp"

#include "core/ascii.hpp"
#include "core/files.hpp"
#include "formats/ginpkg.hpp"
#include "formats/ym2612_format_adapter.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <string_view>
#include <utility>
#include <ym2612_format/converter.hpp>

namespace formats {
namespace {

using ym2612_format::Format;
using ym2612_format::FormatInfo;

const std::vector<FormatInfo> &known_formats() {
  static const auto formats = ym2612_format::all_formats();
  return formats;
}

/// Null for an extension no format has.
const FormatInfo *format_info(const std::filesystem::path &path) {
  const auto format =
      ym2612_format::format_from_string(path.extension().string());
  const auto &formats = known_formats();
  const auto found =
      std::find_if(formats.begin(), formats.end(),
                   [&](const auto &info) { return info.format == format; });
  return found == formats.end() ? nullptr : &*found;
}

/// .gin is read only, and .ginpkg is written by its own rules.
bool is_saved_in(const FormatInfo &info) {
  return info.can_write && info.format != Format::Gin &&
         info.format != Format::Ginpkg;
}

} // namespace

PatchLoadResult load_patch_from_file(const std::filesystem::path &path) {
  if (!std::filesystem::is_regular_file(path)) {
    return {.message = "File not found: " + path.string()};
  }
  const auto *info = format_info(path);
  if (info == nullptr || !info->can_read) {
    return {.message =
                "Unsupported file extension: " + lowercase_extension(path)};
  }

  const bool package = info->format == Format::Ginpkg;
  std::vector<ym2612::Patch> patches;
  if (!package) {
    patches = adapter::read_file(info->format, path);
  } else if (auto current = ginpkg::load_patch(path)) {
    patches.push_back(std::move(*current));
  }
  if (patches.empty()) {
    return {.message = info->format == Format::Mml
                           ? "No instruments found in MML file."
                           : "Failed to load " +
                                 (package ? "GINPKG" : info->name) + " patch."};
  }
  for (auto &patch : patches) {
    if (patch.name.empty()) {
      patch.name = path.stem().string();
    }
  }
  return {.status = patches.size() == 1 ? PatchLoadStatus::Success
                                        : PatchLoadStatus::MultiInstrument,
          .patches = std::move(patches)};
}

bool write_patch(const ym2612::Patch &patch, const std::filesystem::path &path,
                 const std::filesystem::path &source) {
  const auto *info = format_info(path);
  if (info != nullptr && info->format == Format::Ginpkg) {
    return ginpkg::save_patch(path, patch);
  }
  if (info == nullptr || !is_saved_in(*info)) {
    return false;
  }
  const auto original =
      info->format == Format::Fui && readable_format(source) == Format::Fui
          ? megatoy::files::read_bytes(source)
          : std::nullopt;
  const auto bytes = adapter::serialize(
      info->format, patch, original.value_or(std::vector<std::uint8_t>{}));
  return bytes &&
         megatoy::files::write_through_temporary(
             path, [&](const std::filesystem::path &temporary) {
               if (!info->is_text) {
                 return megatoy::files::write_bytes(temporary, *bytes);
               }
               // With the system's own line ends.
               std::ofstream file(temporary);
               file.write(reinterpret_cast<const char *>(bytes->data()),
                          static_cast<std::streamsize>(bytes->size()));
               return static_cast<bool>(file.flush());
             });
}

std::string SaveFormatInfo::display_name() const {
  if (extension.empty()) {
    return label;
  }
  if (label.empty()) {
    return extension;
  }
  return extension + " (" + label + ")";
}

std::vector<SaveFormatInfo> save_formats() {
  static constexpr std::array<std::string_view, 6> kFirst = {
      ".dmp", ".fui", ".eif", ".tfi", ".vgi", ".mml"};
  std::vector<SaveFormatInfo> formats;
  for (const auto &info : known_formats()) {
    if (is_saved_in(info)) {
      formats.push_back({"." + info.extension, info.name});
    }
  }
  std::sort(formats.begin(), formats.end(), [](const auto &a, const auto &b) {
    const auto key = [](const SaveFormatInfo &format) {
      return std::pair(
          std::find(kFirst.begin(), kFirst.end(), format.extension),
          std::string_view(format.label));
    };
    return key(a) < key(b);
  });
  return formats;
}

std::string lowercase_extension(const std::filesystem::path &path) {
  return megatoy::ascii::lower(path.extension().string());
}

std::optional<Format> readable_format(const std::filesystem::path &path) {
  const auto *info = format_info(path);
  return info != nullptr && info->can_read ? std::optional(info->format)
                                           : std::nullopt;
}

bool holds_several_patches(const std::filesystem::path &path) {
  const auto *info = format_info(path);
  if (info == nullptr) {
    return false;
  }
  switch (info->format) {
  case Format::Mml:    // One instrument per @ definition.
  case Format::Dmf:    // A module's instruments.
  case Format::Fur:    // A module's instruments.
  case Format::Opm:    // A bank.
  case Format::Ginpkg: // The current patch and its versions.
  case Format::Vgm:    // The instruments a register log plays.
    return true;
  default:
    return false;
  }
}

} // namespace formats
