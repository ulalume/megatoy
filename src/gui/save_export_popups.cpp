#include "save_export_popups.hpp"

#include "app/save_actions.hpp"
#include "gui/components/menu_rows.hpp"
#include "platform/platform_config.hpp"
#include <imgui.h>
#if defined(MEGATOY_PLATFORM_WEB)
#include "gui/patch_save_dialog.hpp"
#include <utility>
#endif

namespace ui {

#if defined(MEGATOY_PLATFORM_WEB)
namespace {

constexpr const char *kSaveAsMenuId = "##save_as_menu";
constexpr const char *kSaveToStorageTitle = "Save to Browser Storage";

/// The two ways out of the editor, under the button that asked for them.
void render_save_as_menu(patches::PatchSession &session,
                         AppState::SaveAsState &state,
                         const std::optional<ImVec2> &anchor) {
  if (anchor) {
    ImGui::SetNextWindowPos(*anchor);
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
    app::download_current_patch(session, *download_extension);
  }
  if (save_to_storage) {
    app::ask_save_to_storage(session, state.dialog);
  }
}

} // namespace
#endif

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

void render_save_export_popups(patches::PatchSession &session,
                               AppState::SaveAsState &state,
                               SaveAsMenuPlace &menu) {
#if defined(MEGATOY_PLATFORM_WEB)
  if (state.to_storage_requested) {
    state.to_storage_requested = false;
    app::ask_save_to_storage(session, state.dialog);
  }
  if (state.requested) {
    ImGui::OpenPopup(kSaveAsMenuId);
    state.requested = false;
    menu.anchor = std::exchange(menu.clicked, std::nullopt);
  }
  render_save_as_menu(session, state, menu.anchor);
  render_patch_save_dialog(
      kSaveToStorageTitle, "Save", state.dialog, session.save_formats(),
      session.repository().workspace(),
      [&session](const std::filesystem::path &folder, const std::string &stem,
                 const std::string &extension, bool overwrite) {
        app::save_to_storage(session, folder, stem, extension, overwrite);
      });
#else
  (void)menu;
  if (state.requested) {
    state.requested = false;
    app::save_as(session);
  }
#endif
}

} // namespace ui
