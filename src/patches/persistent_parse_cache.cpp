#include "patches/persistent_parse_cache.hpp"

#include "core/files.hpp"

#include <chrono>
#include <exception>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <system_error>
#include <utility>

namespace patches {

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PatchEntry, name, relative_path, full_path,
                                   format, is_directory, instrument_index,
                                   source_relative_path, container_item_id,
                                   children)
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE(PersistentParseCache::Entry, path, label,
                                   size, mtime_ms, last_used, subtree)

namespace {

constexpr int kSchemaVersion = 3;

std::string key_of(const std::string &label, const std::string &path) {
  return label + '\n' + path;
}

std::int64_t milliseconds(std::filesystem::file_time_type modified) {
  return std::chrono::floor<std::chrono::milliseconds>(
             modified.time_since_epoch())
      .count();
}

std::int64_t seconds_now() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

} // namespace

void PersistentParseCache::load(std::filesystem::path file_path) {
  std::lock_guard lock(mutex_);
  file_path_ = std::move(file_path);
  entries_.clear();
  by_key_.clear();
  dirty_ = false;

  const auto bytes = megatoy::files::read_bytes(file_path_);
  if (!bytes) {
    return;
  }
  const auto json = nlohmann::json::parse(*bytes, nullptr, false);
  const auto version = json.find("version");
  const auto entries = json.find("entries");
  if (version == json.end() || *version != kSchemaVersion ||
      entries == json.end() || !entries->is_array()) {
    return;
  }
  for (const auto &item : *entries) {
    try {
      put(item.get<Entry>());
    } catch (const std::exception &) {
      // One that cannot be read is parsed again.
    }
  }
}

bool PersistentParseCache::save() {
  std::lock_guard lock(mutex_);
  if (!dirty_) {
    return true;
  }
  if (file_path_.empty()) {
    return false;
  }

  auto entry = entries_.begin();
  if (entries_.size() > kMaxEntries) {
    std::advance(entry, entries_.size() - kMaxEntries);
  }
  auto entries = nlohmann::json::array();
  for (; entry != entries_.end(); ++entry) {
    entries.push_back(*entry);
  }
  const nlohmann::json root = {{"version", kSchemaVersion},
                               {"entries", std::move(entries)}};

  std::error_code error;
  if (file_path_.has_parent_path()) {
    std::filesystem::create_directories(file_path_.parent_path(), error);
    if (error) {
      return false;
    }
  }
  dirty_ = !megatoy::files::write_through_temporary(
      file_path_, [&](const std::filesystem::path &temporary) {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        // A path may hold bytes that are not UTF-8.
        output << root.dump(-1, ' ', false,
                            nlohmann::json::error_handler_t::replace)
               << '\n';
        return static_cast<bool>(output);
      });
  return !dirty_;
}

std::optional<PatchEntry> PersistentParseCache::lookup(
    const std::filesystem::path &absolute_path, std::uintmax_t file_size,
    std::filesystem::file_time_type modified, const std::string &root_label) {
  std::lock_guard lock(mutex_);
  const auto found =
      by_key_.find(key_of(root_label, absolute_path.generic_string()));
  if (found == by_key_.end() || found->second->size != file_size ||
      found->second->mtime_ms != milliseconds(modified)) {
    return std::nullopt;
  }
  found->second->last_used = seconds_now();
  entries_.splice(entries_.end(), entries_, found->second);
  return found->second->subtree;
}

void PersistentParseCache::store(const std::filesystem::path &absolute_path,
                                 std::uintmax_t file_size,
                                 std::filesystem::file_time_type modified,
                                 const std::string &root_label,
                                 const PatchEntry &subtree) {
  std::lock_guard lock(mutex_);
  put({absolute_path.generic_string(), root_label, file_size,
       milliseconds(modified), seconds_now(), subtree});
  dirty_ = true;
}

void PersistentParseCache::put(Entry entry) {
  const auto key = key_of(entry.label, entry.path);
  if (const auto old = by_key_.find(key); old != by_key_.end()) {
    entries_.erase(old->second);
  }
  entries_.push_back(std::move(entry));
  by_key_[key] = std::prev(entries_.end());
}

bool PersistentParseCache::dirty() const {
  std::lock_guard lock(mutex_);
  return dirty_;
}

} // namespace patches
