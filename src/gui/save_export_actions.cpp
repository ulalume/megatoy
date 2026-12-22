#include "save_export_actions.hpp"
#include "components/common.hpp"
#include "core/status.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/save_as_dialog.hpp"
#include "patches/patch_repository.hpp"
#include "patches/patch_session.hpp"
#include "platform/platform_config.hpp"
#include <filesystem>
#include <imgui.h>
#include <optional>
#include <string>
#if defined(MEGATOY_PLATFORM_WEB)
#include "gui/patch_save_dialog.hpp"
#include "patches/filename_utils.hpp"
#include "platform/web/web_storage_bootstrap.hpp"
#include "platform/web/web_workspace_download.hpp"
#endif

namespace ui {

const char *save_label_for(const patches::PatchSession &session,
                           bool is_user_patch) {
  return session.save_label_for(is_user_patch);
}

std::string saved_path_label(const patches::PatchSession &session,
                             const std::filesystem::path &path) {
  const auto relative = session.repository().to_relative_path(path);
  return display_preset_path(
      session.repository().display_path(relative.generic_string()));
}

namespace {

void announce_save(patches::PatchSession &session,
                   const patches::SaveResult &result) {
  if (result.is_success()) {
    megatoy::status::success("Saved " + saved_path_label(session, result.path));
  } else if (!result.is_cancelled()) {
    megatoy::status::error(result.error_message.empty() ? "Failed to save patch"
                                                        : result.error_message);
  }
}

#if defined(MEGATOY_PLATFORM_WEB)

std::string save_as_stem_suggestion(const patches::PatchSession &session) {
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

constexpr const char *kSaveAsMenuId = "##save_as_menu";
constexpr const char *kSaveToStorageTitle = "Save to Browser Storage";

void open_save_to_storage_dialog(patches::PatchSession &session,
                                 SaveExportState &state) {
  auto &dialog = state.save_as_dialog;
  dialog.stem = save_as_stem_suggestion(session);
  dialog.extension = default_save_as_extension(
      std::filesystem::path(session.current_patch_path()).extension().string(),
      session.save_formats());

  dialog.folder = save_as_initial_folder(
      save_as_folder_choices(session.repository().workspace().folders()),
      default_save_as_folder(session.writable_source_folder(),
                             platform::web::default_workspace_folder()));
  dialog.requested = true;
}

/// The two ways out of the editor, under the button that asked for them.
void render_save_as_menu(patches::PatchSession &session,
                         SaveExportState &state) {
  if (state.save_as_menu_anchor) {
    ImGui::SetNextWindowPos(*state.save_as_menu_anchor);
  }
  if (!ui::begin_popup(kSaveAsMenuId)) {
    return;
  }

  const auto download_extension = download_format_menu(session);
  bool save_to_storage = false;
  if (ImGui::MenuItem("Save to Browser Storage...")) {
    save_to_storage = true;
  }
  ui::end_popup();

  if (download_extension) {
    download_current_patch(session, *download_extension);
  }
  if (save_to_storage) {
    open_save_to_storage_dialog(session, state);
  }
}

#endif

} // namespace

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
                    save_as_stem_suggestion(session));
}
#endif

void trigger_save(patches::PatchSession &session) {
  const auto result = session.save_current_patch();
  if (result.is_success()) {
    session.set_current_patch_path(
        session.repository().to_relative_path(result.path));
  }
  announce_save(session, result);
}

std::optional<std::string>
download_format_menu(const patches::PatchSession &session) {
  std::optional<std::string> extension;
  if (ui::begin_menu("Download")) {
    for (const auto &format : session.save_formats()) {
      if (ImGui::MenuItem(format.display_name().c_str())) {
        extension = format.extension;
      }
    }
    ui::end_menu();
  }
  return extension;
}

void request_save_to_storage(SaveExportState &state) {
#if defined(MEGATOY_PLATFORM_WEB)
  state.save_to_storage_requested = true;
#else
  (void)state;
#endif
}

void request_save_as(SaveExportState &state) {
  state.save_as_requested = true;
#if defined(MEGATOY_PLATFORM_WEB)
  // Under the button only when the button asked; a shortcut or a menu puts
  // it at the pointer, which is on screen however far the editor is scrolled.
  state.save_as_menu_anchor.reset();
#endif
}

void render_save_export_popups(patches::PatchSession &session,
                               SaveExportState &state) {
#if defined(MEGATOY_PLATFORM_WEB)
  if (state.save_to_storage_requested) {
    state.save_to_storage_requested = false;
    open_save_to_storage_dialog(session, state);
  }
  if (state.save_as_requested) {
    ImGui::OpenPopup(kSaveAsMenuId);
    state.save_as_requested = false;
  }
  render_save_as_menu(session, state);
  render_patch_save_dialog(
      kSaveToStorageTitle, "Save", state.save_as_dialog, session.save_formats(),
      session.repository().workspace(),
      [&session](const std::filesystem::path &folder, const std::string &stem,
                 const std::string &extension, bool overwrite) {
        announce_save(session, overwrite
                                   ? session.save_current_patch_as_in_forced(
                                         folder, extension, stem)
                                   : session.save_current_patch_as_in(
                                         folder, extension, stem));
      });
#else
  // The file dialog asks for the format too, starting on the patch's own.
  if (state.save_as_requested) {
    state.save_as_requested = false;
    announce_save(session,
                  session.save_current_patch_as(default_save_as_extension(
                      std::filesystem::path(session.current_patch_path())
                          .extension()
                          .string(),
                      session.save_formats())));
  }
#endif
}

} // namespace ui
