#pragma once

#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include <filesystem>
#include <functional>
#include <vector>

namespace platform::web {

/**
 * Ask for files from the user's disk with the browser's file picker.
 *
 * The chosen files are read into scratch storage, and `on_files` gets their
 * paths from deliver_imported_files on a later frame; the scratch copies are
 * removed once it returns. It is not called if the user cancels.
 */
void import_files(
    std::function<void(const std::vector<std::filesystem::path> &)> on_files);

/// Hands each import whose files have been read to its `on_files`.
void deliver_imported_files();

} // namespace platform::web

#endif
