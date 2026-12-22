#include "app/save_actions.hpp"

#include "core/status.hpp"
#include "patches/patch_display.hpp"
#include "patches/patch_repository.hpp"
#include "patches/patch_session.hpp"
#include "patches/save_as_dialog.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "patches/filename_utils.hpp"
#include "platform/web/web_storage_bootstrap.hpp"
#include "platform/web/web_workspace_download.hpp"
#endif

namespace app {
namespace {

void announce_save(const patches::PatchSession &session,
                   const patches::SaveResult &result) {
  if (result.is_success()) {
    megatoy::status::success("Saved " + saved_path_label(session, result.path));
  } else if (!result.is_cancelled()) {
    megatoy::status::error(result.error_message.empty() ? "Failed to save patch"
                                                        : result.error_message);
  }
}

/// The current patch's own format where it is one to save in.
std::string suggested_extension(const patches::PatchSession &session) {
  return patches::default_save_as_extension(
      std::filesystem::path(session.current_patch_path()).extension().string(),
      session.save_formats());
}

#if defined(MEGATOY_PLATFORM_WEB)
std::string suggested_stem(const patches::PatchSession &session) {
  if (!session.current_patch_path().empty()) {
    const auto extension = std::filesystem::path(session.current_patch_path())
                               .extension()
                               .string();
    const bool imported_container_child =
        extension != ".ginpkg" &&
        session.current_patch_selection_path() != session.current_patch_path();
    if (!imported_container_child) {
      return std::filesystem::path(session.current_patch_path())
          .stem()
          .string();
    }
  }
  const auto &imported_name = session.current_patch().name;
  const auto sanitized = patches::sanitize_filename(imported_name);
  return sanitized.empty() ? "patch" : sanitized;
}
#endif

} // namespace

std::string saved_path_label(const patches::PatchSession &session,
                             const std::filesystem::path &path) {
  const auto relative = session.repository().to_relative_path(path);
  return patches::display_preset_path(
      session.repository().display_path(relative.generic_string()));
}

void save_in_place(patches::PatchSession &session) {
  const auto result = session.save_current_patch();
  if (result.is_success()) {
    session.set_current_patch_path(
        session.repository().to_relative_path(result.path));
  }
  announce_save(session, result);
}

#if defined(MEGATOY_PLATFORM_WEB)
void download_patch_as(const ym2612::Patch &patch, const std::string &extension,
                       const std::string &stem) {
  if (platform::web::download_patch(patch, extension, stem)) {
    megatoy::status::success("Download started.");
  } else {
    megatoy::status::error("Failed to prepare " + extension + " download.");
  }
}

void download_current_patch(patches::PatchSession &session,
                            const std::string &extension) {
  download_patch_as(session.current_patch(), extension,
                    suggested_stem(session));
}

void ask_save_to_storage(const patches::PatchSession &session,
                         AppState::PatchSaveDialogState &dialog) {
  dialog.stem = suggested_stem(session);
  dialog.extension = suggested_extension(session);
  dialog.folder = patches::save_as_initial_folder(
      patches::save_as_folder_choices(
          session.repository().workspace().folders()),
      session.writable_source_folder().value_or(
          platform::web::default_workspace_folder()));
  dialog.requested = true;
}

void save_to_storage(patches::PatchSession &session,
                     const AppState::PatchSaveDialogState &answer) {
  announce_save(session,
                answer.overwrites
                    ? session.save_current_patch_as_in_forced(
                          answer.folder, answer.extension, answer.stem)
                    : session.save_current_patch_as_in(
                          answer.folder, answer.extension, answer.stem));
}
#else
void save_as(patches::PatchSession &session) {
  announce_save(session,
                session.save_current_patch_as(suggested_extension(session)));
}
#endif

} // namespace app
