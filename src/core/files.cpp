#include "core/files.hpp"

#include <fstream>
#include <iterator>

#if defined(_WIN32)
#include <windows.h>
#endif

namespace megatoy::files {

std::filesystem::path normalize_path(const std::filesystem::path &path) {
  std::error_code ec;
  auto resolved = std::filesystem::weakly_canonical(path, ec);
  return ec ? path.lexically_normal() : resolved;
}

bool paths_equal(const std::filesystem::path &lhs,
                 const std::filesystem::path &rhs) {
  return normalize_path(lhs) == normalize_path(rhs);
}

bool within(const std::filesystem::path &path,
            const std::filesystem::path &folder) {
  const auto relative =
      path.lexically_normal().lexically_relative(folder.lexically_normal());
  return !relative.empty() && *relative.begin() != "..";
}

std::optional<std::vector<std::uint8_t>>
read_bytes(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    return std::nullopt;
  }
  return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),
                                   std::istreambuf_iterator<char>());
}

bool write_bytes(const std::filesystem::path &path,
                 const std::vector<std::uint8_t> &bytes) {
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char *>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  return static_cast<bool>(file.flush());
}

bool replace(const std::filesystem::path &source,
             const std::filesystem::path &destination, std::error_code &error) {
#if defined(_WIN32)
  if (::MoveFileExW(source.c_str(), destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    error.clear();
    return true;
  }
  error = std::error_code(static_cast<int>(::GetLastError()),
                          std::system_category());
  return false;
#else
  std::filesystem::rename(source, destination, error);
  return !error;
#endif
}

bool write_through_temporary(
    const std::filesystem::path &path,
    const std::function<bool(const std::filesystem::path &temporary)> &write) {
  const auto temporary =
      path.parent_path() / ("." + path.filename().string() + ".tmp");
  std::error_code error;
  if (write(temporary) && replace(temporary, path, error)) {
    return true;
  }
  std::filesystem::remove(temporary, error);
  return false;
}

} // namespace megatoy::files
