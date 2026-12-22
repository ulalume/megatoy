#pragma once

#include "app/state.hpp"
#include "platform/platform_config.hpp"
#include <filesystem>
#include <string>

namespace patches {
class PatchSession;
}

namespace app {

/// `path` as the user knows it, not the absolute one.
std::string saved_path_label(const patches::PatchSession &session,
                             const std::filesystem::path &path);

/// Save a patch the session can save in place.
void save_in_place(patches::PatchSession &session);

#if defined(MEGATOY_PLATFORM_WEB)
/// Hand `patch` to the browser as a download named `stem`, and say how it
/// went.
void download_patch_as(const ym2612::Patch &patch, const std::string &extension,
                       const std::string &stem);
/// Serialize the editor's patch in one format and hand it to the browser.
void download_current_patch(patches::PatchSession &session,
                            const std::string &extension);

/// Opens the browser storage dialog on the name, format and folder that suit
/// the editor's patch.
void ask_save_to_storage(const patches::PatchSession &session,
                         AppState::PatchSaveDialogState &dialog);
/// Save the editor's patch as that dialog was answered.
void save_to_storage(patches::PatchSession &session,
                     const std::filesystem::path &folder,
                     const std::string &stem, const std::string &extension,
                     bool overwrite);
#else
/// Save the editor's patch where the native dialog says. It asks for the
/// format too, starting on the patch's own.
void save_as(patches::PatchSession &session);
#endif

} // namespace app
