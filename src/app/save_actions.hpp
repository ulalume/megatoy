#pragma once

#include "app/state.hpp"
#include <string>

namespace patches {
class PatchSession;
}

namespace app {

/// Save a patch the session can save in place.
void save_in_place(patches::PatchSession &session);

#if defined(__EMSCRIPTEN__)
/// Hand `patch`, opened from the file `source` if any, to the browser as a
/// download named `stem`, and say how it went.
void download_patch_as(const ym2612::Patch &patch, const std::string &extension,
                       const std::string &stem,
                       const std::filesystem::path &source);
/// Serialize the editor's patch in one format and hand it to the browser.
void download_current_patch(patches::PatchSession &session,
                            const std::string &extension);

/// Opens the browser storage dialog on the name, format and folder that suit
/// the editor's patch.
void ask_save_to_storage(const patches::PatchSession &session,
                         AppState::SaveAsState &state);
/// Save the editor's patch as that dialog was answered.
void save_to_storage(patches::PatchSession &session,
                     const AppState::PatchSaveRequest &answer);
#else
/// Save the editor's patch where the native dialog says. It asks for the
/// format too, starting on the patch's own.
void save_as(patches::PatchSession &session);
#endif

} // namespace app
