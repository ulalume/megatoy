#include "formats/ginpkg.hpp"

#include "core/files.hpp"
#include "core/utc_time.hpp"
#include "core/utf8_utils.hpp"

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <memory>
#include <miniz.h>
#include <nlohmann/json.hpp>
#include <random>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace formats::ginpkg {
namespace {

constexpr const char *kCurrentFile = "current.gin";
constexpr const char *kHistoryFile = "history.json";
constexpr std::string_view kSnapshotExtension = ".gin";
constexpr std::size_t kUuidDigits = 32;

std::string snapshot_file(const Version &version) {
  return version.uuid + std::string(kSnapshotExtension);
}

/// What `action` returns or, noted in the log, an empty value when it throws.
template <typename Action>
auto logging_failure(const char *what, Action &&action) {
  try {
    return action();
  } catch (const std::exception &error) {
    std::cerr << "Failed to " << what << " ginpkg: " << error.what()
              << std::endl;
    return decltype(action()){};
  }
}

/// A random (version 4) UUID as kUuidDigits hexadecimal digits.
std::string generate_uuid() {
  std::random_device device;
  std::mt19937_64 generator(device());
  const std::uint64_t high = (generator() & ~0xF000ull) | 0x4000ull;
  const std::uint64_t low = (generator() & ~(3ull << 62)) | (2ull << 62);
  std::ostringstream digits;
  digits << std::hex << std::setfill('0') << std::setw(16) << high
         << std::setw(16) << low;
  return digits.str();
}

std::optional<std::string> read_entry(mz_zip_archive &archive,
                                      const std::string &name) {
  std::size_t size = 0;
  void *data =
      mz_zip_reader_extract_file_to_heap(&archive, name.c_str(), &size, 0);
  if (data == nullptr) {
    return std::nullopt;
  }
  std::string contents(static_cast<const char *>(data), size);
  mz_free(data);
  return contents;
}

/// The text at `key`; empty when there is none.
std::string text_at(const nlohmann::json &json, const char *key) {
  const auto found = json.find(key);
  return found != json.end() && found->is_string() ? found->get<std::string>()
                                                   : std::string{};
}

/// A history that cannot be read counts as none.
void read_history(Package &package, const std::string &text) {
  const auto json = nlohmann::json::parse(text, nullptr, false);
  if (const auto current = json.find("current"); current != json.end()) {
    package.current_timestamp = text_at(*current, "timestamp");
  }
  const auto versions = json.find("versions");
  if (versions == json.end() || !versions->is_array()) {
    return;
  }
  for (const auto &entry : *versions) {
    Version version{text_at(entry, "uuid"),
                    text_at(entry, "timestamp"),
                    text_at(entry, "comment"),
                    {}};
    if (!version.uuid.empty()) {
      package.versions.push_back(std::move(version));
    }
  }
}

/// Puts the versions that the history lacks, which are named by a UUID, before
/// those it has.
void add_unlisted_versions(Package &package, mz_zip_archive &archive) {
  std::vector<Version> versions;
  for (mz_uint index = 0; index < mz_zip_reader_get_num_files(&archive);
       ++index) {
    mz_zip_archive_file_stat stat;
    if (!mz_zip_reader_file_stat(&archive, index, &stat)) {
      continue;
    }
    std::string_view name = stat.m_filename;
    if (!name.ends_with(kSnapshotExtension)) {
      continue;
    }
    name.remove_suffix(kSnapshotExtension.size());
    if (name.size() == kUuidDigits &&
        name.find_first_not_of("0123456789abcdef") == name.npos &&
        std::none_of(package.versions.begin(), package.versions.end(),
                     [&](const auto &listed) { return listed.uuid == name; })) {
      versions.push_back({.uuid = std::string(name)});
    }
  }
  package.versions.insert(package.versions.begin(),
                          std::make_move_iterator(versions.begin()),
                          std::make_move_iterator(versions.end()));
}

std::string history_text(const Package &package) {
  auto versions = nlohmann::json::array();
  for (const auto &version : package.versions) {
    auto &entry = versions.emplace_back(nlohmann::json{
        {"uuid", version.uuid}, {"timestamp", version.timestamp}});
    if (!version.comment.empty()) {
      entry["comment"] = version.comment;
    }
  }
  return nlohmann::json{{"versions", std::move(versions)},
                        {"current", {{"timestamp", package.current_timestamp}}}}
      .dump(2);
}

/// A write that fails leaves the package there with its versions.
bool write_package(const std::filesystem::path &path, const Package &package) {
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  const auto history = history_text(package);
  return megatoy::files::write_through_temporary(
      path, [&](const std::filesystem::path &temporary) {
        mz_zip_archive archive{};
        if (!mz_zip_writer_init_file(
                &archive, megatoy::utf8::from_path(temporary).c_str(), 0)) {
          return false;
        }
        const auto add = [&](const std::string &name,
                             const std::string &content) {
          return mz_zip_writer_add_mem(&archive, name.c_str(), content.data(),
                                       content.size(), MZ_NO_COMPRESSION) != 0;
        };
        bool ok =
            add(kCurrentFile, package.current) && add(kHistoryFile, history);
        for (const auto &version : package.versions) {
          ok = ok && (!version.snapshot ||
                      add(snapshot_file(version), *version.snapshot));
        }
        ok = mz_zip_writer_finalize_archive(&archive) && ok;
        return mz_zip_writer_end(&archive) && ok;
      });
}

} // namespace

std::optional<Package> load_package(const std::filesystem::path &path) {
  return logging_failure("load", [&]() -> std::optional<Package> {
    mz_zip_archive archive{};
    if (!mz_zip_reader_init_file(&archive,
                                 megatoy::utf8::from_path(path).c_str(), 0)) {
      throw std::runtime_error("not a zip file");
    }
    const std::unique_ptr<mz_zip_archive, decltype(&mz_zip_reader_end)> closing(
        &archive, mz_zip_reader_end);

    auto current = read_entry(archive, kCurrentFile);
    if (!current) {
      throw std::runtime_error("no current.gin");
    }
    Package package;
    package.current = std::move(*current);
    read_history(package,
                 read_entry(archive, kHistoryFile).value_or(std::string{}));
    add_unlisted_versions(package, archive);
    for (auto &version : package.versions) {
      version.snapshot = read_entry(archive, snapshot_file(version));
    }
    return package;
  });
}

bool save_patch(const std::filesystem::path &path, const ym2612::Patch &patch) {
  return logging_failure("save", [&] {
    Package package;
    if (std::filesystem::exists(path)) {
      auto existing = load_package(path);
      if (!existing) {
        return false;
      }
      package = std::move(*existing);
    }
    if (package.current_timestamp.empty()) {
      package.current_timestamp = megatoy::utc_timestamp();
    }
    if (!package.current.empty()) {
      package.versions.push_back({generate_uuid(),
                                  std::move(package.current_timestamp),
                                  {},
                                  std::move(package.current)});
      package.current_timestamp = megatoy::utc_timestamp();
    }
    package.current = nlohmann::json(patch).dump(2);
    return write_package(path, package);
  });
}

std::optional<ym2612::Patch> read_patch(const std::optional<std::string> &gin) {
  return logging_failure("read", [&]() -> std::optional<ym2612::Patch> {
    if (!gin) {
      return std::nullopt;
    }
    return nlohmann::json::parse(*gin).get<ym2612::Patch>();
  });
}

std::optional<ym2612::Patch> load_patch(const std::filesystem::path &path,
                                        const std::string &uuid) {
  const auto package = load_package(path);
  if (!package) {
    return std::nullopt;
  }
  if (uuid.empty()) {
    return read_patch(package->current);
  }
  const auto version =
      std::find_if(package->versions.begin(), package->versions.end(),
                   [&](const auto &saved) { return saved.uuid == uuid; });
  return version == package->versions.end() ? std::nullopt
                                            : read_patch(version->snapshot);
}

} // namespace formats::ginpkg
