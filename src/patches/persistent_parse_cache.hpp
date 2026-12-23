#pragma once

#include "patches/patch_repository.hpp"
#include <cstdint>
#include <filesystem>
#include <list>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>

namespace patches {

/// What the banks and packages hold as they were last parsed, kept in a file
/// once load() has named one. Safe to use from several threads.
class PersistentParseCache {
public:
  /// How many the file keeps, the last used ones.
  static constexpr std::size_t kMaxEntries = 2048;

  void load(std::filesystem::path file_path);
  bool save();

  std::optional<PatchEntry> lookup(const std::filesystem::path &absolute_path,
                                   std::uintmax_t file_size,
                                   std::filesystem::file_time_type modified,
                                   const std::string &root_label);
  void store(const std::filesystem::path &absolute_path,
             std::uintmax_t file_size, std::filesystem::file_time_type modified,
             const std::string &root_label, const PatchEntry &subtree);

  /// Whether save() has anything to write. A lookup alone changes only when
  /// an entry was last used, which goes to the file with the next store().
  bool dirty() const;

  /// An entry as the file has it.
  struct Entry {
    std::string path;
    std::string label;
    std::uintmax_t size = 0;
    std::int64_t mtime_ms = 0;
    /// In seconds.
    std::int64_t last_used = 0;
    PatchEntry subtree;
  };

private:
  void put(Entry entry);

  mutable std::mutex mutex_;
  std::filesystem::path file_path_;
  /// The one used longest ago first.
  std::list<Entry> entries_;
  /// entries_ by label and path: a file is listed once by each folder it is
  /// in.
  std::unordered_map<std::string, std::list<Entry>::iterator> by_key_;
  bool dirty_ = false;
};

} // namespace patches
