#pragma once

#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include <filesystem>
#include <string_view>

namespace ym2612 {
struct Patch;
}

namespace platform::web {

/// Download a workspace file directly, or a directory and its contents as ZIP.
bool download_workspace_path(const std::filesystem::path &path);

/// Downloads `patch` without saving it, in the format `extension` (with its
/// dot) names. The file takes the patch's name when `filename_stem` is empty.
bool download_patch(const ym2612::Patch &patch, std::string_view extension,
                    std::string_view filename_stem);

} // namespace platform::web

#endif
