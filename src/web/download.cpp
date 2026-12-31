#include "web/download.hpp"

#include "core/files.hpp"
#include "formats/patch_io.hpp"
#include "patches/filename_utils.hpp"
#include "platform/file_system.hpp"

#include <algorithm>
#include <emscripten.h>
#include <memory>
#include <miniz.h>
#include <string>
#include <system_error>

namespace web {

// clang-format off
EM_JS(void, megatoy_download_bytes,
      (const char *filename, const void *data, int size), {
  const link = document.createElement("a");
  link.href = URL.createObjectURL(
      new Blob([HEAPU8.slice(data, data + size)],
               {type: "application/octet-stream"}));
  link.download = UTF8ToString(filename);
  link.style.display = "none";
  document.body.appendChild(link);
  link.click();
  setTimeout(function() {
    URL.revokeObjectURL(link.href);
    link.remove();
  }, 0);
});
// clang-format on

namespace {

/// A file as it is; false when it cannot be read or is empty.
bool download_file(const std::filesystem::path &path, const std::string &name) {
  const auto bytes = megatoy::files::read_bytes(path);
  if (!bytes || bytes->empty()) {
    return false;
  }
  megatoy_download_bytes(name.c_str(), bytes->data(),
                         static_cast<int>(bytes->size()));
  return true;
}

bool add_directory(mz_zip_archive &archive,
                   const std::filesystem::path &directory,
                   const std::string &name) {
  if (!mz_zip_writer_add_mem(&archive, (name + "/").c_str(), nullptr, 0,
                             MZ_NO_COMPRESSION)) {
    return false;
  }
  auto entries = platform::read_directory(directory);
  std::sort(entries.begin(), entries.end(),
            [](const auto &lhs, const auto &rhs) {
              return lhs.path.filename() < rhs.path.filename();
            });
  return std::all_of(entries.begin(), entries.end(), [&](const auto &entry) {
    const auto inside = name + "/" + entry.path.filename().string();
    if (entry.is_directory) {
      return add_directory(archive, entry.path, inside);
    }
    const auto bytes = entry.is_regular_file
                           ? megatoy::files::read_bytes(entry.path)
                           : std::nullopt;
    return !bytes ||
           mz_zip_writer_add_mem(&archive, inside.c_str(), bytes->data(),
                                 bytes->size(), MZ_BEST_SPEED) != 0;
  });
}

/// `name` as a file may be called, or `fallback` where nothing is left of it.
std::string file_stem(const std::string &name, const char *fallback) {
  auto stem = patches::sanitize_filename(name);
  return stem.empty() ? fallback : stem;
}

} // namespace

bool download_workspace_path(const std::filesystem::path &path) {
  std::error_code ec;
  if (!std::filesystem::is_directory(path, ec)) {
    return download_file(path, path.filename().string());
  }

  mz_zip_archive archive{};
  if (!mz_zip_writer_init_heap(&archive, 0, 0)) {
    return false;
  }
  const auto name = file_stem(path.filename().string(), "patches");
  void *data = nullptr;
  std::size_t size = 0;
  const bool complete =
      add_directory(archive, path, name) &&
      mz_zip_writer_finalize_heap_archive(&archive, &data, &size);
  const std::unique_ptr<void, decltype(&mz_free)> owned(data, &mz_free);
  mz_zip_writer_end(&archive);
  if (complete) {
    megatoy_download_bytes((name + ".zip").c_str(), data,
                           static_cast<int>(size));
  }
  return complete;
}

bool download_patch(const ym2612::Patch &patch, std::string_view extension,
                    std::string_view filename_stem,
                    const std::filesystem::path &source) {
  auto named = patch;
  named.name = file_stem(
      filename_stem.empty() ? patch.name : std::string(filename_stem), "patch");
  const std::string suffix(extension);
  const auto temporary = std::filesystem::temp_directory_path() /
                         ("megatoy-patch-download" + suffix);
  const bool downloaded = formats::write_patch(named, temporary, source) &&
                          download_file(temporary, named.name + suffix);
  std::error_code ignored;
  std::filesystem::remove(temporary, ignored);
  return downloaded;
}

} // namespace web
