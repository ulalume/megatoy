#include "patches/patch_write.hpp"

#include "patches/filename_utils.hpp"

#include <algorithm>

namespace patches {

bool can_overwrite_in_place(const std::filesystem::path &path) {
  const auto extension = formats::lowercase_extension(path);
  if (extension == ".ginpkg") {
    return true;
  }
  const auto saves = formats::save_formats();
  return !formats::holds_several_patches(path) &&
         std::any_of(saves.begin(), saves.end(), [&](const auto &format) {
           return format.extension == extension;
         });
}

std::vector<formats::SaveFormatInfo>
save_dialog_formats(const std::vector<formats::SaveFormatInfo> &formats,
                    std::string_view first) {
  std::vector<formats::SaveFormatInfo> filters;
  const auto add = [&](const formats::SaveFormatInfo &format) {
    const bool listed =
        std::any_of(filters.begin(), filters.end(), [&](const auto &filter) {
          return filter.extension == format.extension;
        });
    if (!listed) {
      filters.push_back(format);
    }
  };
  for (const auto &format : formats) {
    if (format.extension == first) {
      add(format);
    }
  }
  for (const auto &format : formats) {
    add(format);
  }
  return filters;
}

std::filesystem::path
with_save_extension(std::filesystem::path path,
                    const std::vector<formats::SaveFormatInfo> &formats,
                    std::string_view fallback) {
  const auto extension = formats::lowercase_extension(path);
  const bool writable =
      std::any_of(formats.begin(), formats.end(), [&](const auto &format) {
        return format.extension == extension;
      });
  return writable ? path
                  : append_extension_if_missing(std::move(path), fallback);
}

} // namespace patches
