#pragma once

#include <filesystem>

namespace platform {

inline const char *reveal_in_file_manager_label() {
#if defined(_WIN32)
  return "Show in Explorer";
#elif defined(__APPLE__)
  return "Reveal in Finder";
#else
  return "Show in File Manager";
#endif
}

/// Shows the file or folder at `path` in the folder it is in; on Linux, opens
/// that folder or, given a folder, the folder itself.
void reveal_in_file_manager(const std::filesystem::path &path);

} // namespace platform
