#include "platform/std_file_system.hpp"

#include <fstream>
#include <system_error>

namespace platform {

bool StdFileSystem::exists(const std::filesystem::path &path) const {
  std::error_code ec;
  return std::filesystem::exists(path, ec);
}

bool StdFileSystem::is_directory(const std::filesystem::path &path) const {
  std::error_code ec;
  return is_directory(path, ec);
}

bool StdFileSystem::is_directory(const std::filesystem::path &path,
                                 std::error_code &error) const {
  const auto status = std::filesystem::status(path, error);
  if (error == std::errc::no_such_file_or_directory ||
      error == std::errc::not_a_directory) {
    error.clear();
    return false;
  }
  return !error && std::filesystem::is_directory(status);
}

bool StdFileSystem::create_directories(const std::filesystem::path &path) {
  std::error_code ec;
  std::filesystem::create_directories(path, ec);
  return !ec;
}

std::vector<DirectoryEntry>
StdFileSystem::read_directory(const std::filesystem::path &path) const {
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

bool StdFileSystem::last_write_time(
    const std::filesystem::path &path,
    std::filesystem::file_time_type &result) const {
  std::error_code ec;
  result = std::filesystem::last_write_time(path, ec);
  return !ec;
}

bool StdFileSystem::file_size(const std::filesystem::path &path,
                              std::uintmax_t &result) const {
  std::error_code ec;
  result = std::filesystem::file_size(path, ec);
  return !ec;
}

std::unique_ptr<std::istream>
StdFileSystem::open_read(const std::filesystem::path &path) const {
  auto stream = std::make_unique<std::ifstream>(path, std::ios::binary);
  if (!*stream) {
    return nullptr;
  }
  return stream;
}

std::unique_ptr<std::ostream>
StdFileSystem::open_write(const std::filesystem::path &path,
                          std::ios::openmode mode) {
  if (path.has_parent_path()) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
  }
  auto stream = std::make_unique<std::ofstream>(path, std::ios::binary | mode);
  if (!*stream) {
    return nullptr;
  }
  return stream;
}

} // namespace platform
