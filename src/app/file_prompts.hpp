#pragma once

// The native dialogs that ask the user for a path.

#include "patches/patch_write.hpp"
#include "platform/platform_config.hpp"
#include <string>

struct AppContext;
#if defined(MEGATOY_PLATFORM_WEB)
namespace platform::web {
struct FolderImportResult;
}
#endif

namespace app {

/// Asks where to save a patch and in which format.
patches::SavePathAnswer ask_save_path(const patches::SavePathRequest &request);

/**
 * Bring a folder of patches into the workspace.
 *
 * On desktop this opens the native folder picker and the folder is read in
 * place. The browser cannot reference a folder on disk that way, so there it
 * imports a copy into persistent storage instead. The folder joins the
 * workspace once it has been read or copied, several frames later.
 */
void request_add_workspace_folder(AppContext &ctx);

#if defined(MEGATOY_PLATFORM_WEB)
/// Adds the folder an import left in browser storage to the workspace and
/// says how it went; `failure` begins the words when the import failed.
void add_imported_folder(AppContext &ctx,
                         const platform::web::FolderImportResult &result,
                         const std::string &failure);
#endif

} // namespace app
