#pragma once

#include "patches/patch_repository.hpp"
#include "platform/platform_config.hpp"

#include <filesystem>
#include <string>
#include <vector>

struct AppContext;

/// What the Library asks for: changes to the files it lists.
namespace app {

void request_workspace_folder_removal(AppContext &ctx,
                                      const std::filesystem::path &path);
void request_patch_deletion(AppContext &ctx, const patches::PatchEntry &entry);
void request_patch_move(AppContext &ctx, const patches::PatchEntry &entry,
                        const patches::PatchEntry &destination);
void request_patch_copy(AppContext &ctx, const patches::PatchEntry &entry,
                        const patches::PatchEntry &destination);
void request_files_copy(AppContext &ctx,
                        const std::vector<std::filesystem::path> &files,
                        const patches::PatchEntry &destination);
void request_patch_rename(AppContext &ctx, const patches::PatchEntry &entry);
void request_new_patch(AppContext &ctx, const std::filesystem::path &folder);
void request_new_folder(AppContext &ctx, const std::filesystem::path &parent);
void request_patch_duplicate(AppContext &ctx, const patches::PatchEntry &entry);
/// Write the copy waiting in AppState::patch_duplicate_state as its dialog was
/// answered, and open it.
void save_patch_duplicate(AppContext &ctx, const std::filesystem::path &folder,
                          const std::string &stem, const std::string &extension,
                          bool overwrite);
#if defined(MEGATOY_PLATFORM_WEB)
/// Asks for files and copies them into My Patches as request_files_copy does.
void request_files_import(AppContext &ctx);
/// Hand a folder and what is in it to the browser as a download.
void download_folder(const patches::PatchEntry &entry);
void download_patch_entry(AppContext &ctx, const patches::PatchEntry &entry,
                          const std::string &extension);
#endif

} // namespace app
