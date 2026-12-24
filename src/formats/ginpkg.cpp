#include "formats/ginpkg.hpp"

#include "core/files.hpp"
#include "core/utc_time.hpp"
#include "formats/ym2612_format_adapter.hpp"

#include <algorithm>
#include <iostream>
#include <system_error>

namespace formats::ginpkg {

std::optional<Package> load_package(const std::filesystem::path &path) {
  const auto bytes = megatoy::files::read_bytes(path);
  if (!bytes) {
    return std::nullopt;
  }
  const auto package = ym2612_format::read_ginpkg(bytes->data(), bytes->size());
  if (!ym2612_format::is_ok(package)) {
    std::cerr << "Failed to load ginpkg: "
              << ym2612_format::get_error(package).message << std::endl;
    return std::nullopt;
  }
  return ym2612_format::get_ok(package);
}

bool save_patch(const std::filesystem::path &path, const ym2612::Patch &patch) {
  Package package;
  std::error_code ec;
  if (std::filesystem::exists(path, ec)) {
    auto existing = load_package(path);
    if (!existing) {
      return false;
    }
    package = std::move(*existing);
  }
  package.save(adapter::to_library(patch), megatoy::utc_timestamp());
  const auto bytes = ym2612_format::write_ginpkg(package);
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  // A write that fails leaves the package there with its versions.
  return ym2612_format::is_ok(bytes) &&
         megatoy::files::write_through_temporary(
             path, [&](const std::filesystem::path &temporary) {
               return megatoy::files::write_bytes(temporary,
                                                  ym2612_format::get_ok(bytes));
             });
}

std::optional<ym2612::Patch> read_patch(const std::string &gin) {
  auto patches =
      adapter::read(ym2612_format::Format::Gin, {gin.begin(), gin.end()});
  return patches.empty() ? std::nullopt : std::optional(std::move(patches[0]));
}

std::optional<ym2612::Patch> load_patch(const std::filesystem::path &path,
                                        const std::string &uuid) {
  const auto package = load_package(path);
  if (!package) {
    return std::nullopt;
  }
  if (uuid.empty()) {
    return read_patch(package->gin);
  }
  const auto version =
      std::find_if(package->versions.begin(), package->versions.end(),
                   [&](const auto &saved) { return saved.uuid == uuid; });
  return version == package->versions.end() ? std::nullopt
                                            : read_patch(version->gin);
}

} // namespace formats::ginpkg
