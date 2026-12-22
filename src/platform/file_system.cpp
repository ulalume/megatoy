#include "platform/file_system.hpp"

#include <system_error>
#include <utility>

namespace platform {

std::vector<DirectoryEntry> read_directory(const std::filesystem::path &path) {
  std::vector<DirectoryEntry> entries;
  std::error_code ec;
  for (std::filesystem::directory_iterator it(path, ec), end; !ec && it != end;
       it.increment(ec)) {
    // An entry that cannot be looked at, such as a link to itself, is
    // neither a folder nor a file.
    std::error_code entry_error;
    DirectoryEntry info;
    info.path = it->path();
    info.is_directory = it->is_directory(entry_error);
    info.is_regular_file = it->is_regular_file(entry_error);
    info.is_symlink = it->is_symlink(entry_error);
    entries.push_back(std::move(info));
  }
  if (ec) {
    entries.clear();
  }
  return entries;
}

} // namespace platform
