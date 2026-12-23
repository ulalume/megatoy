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

  if (const auto extension = download_format_menu(session)) {
    app::download_current_patch(session, *extension);
  }
  if (ImGui::MenuItem("Save to Browser Storage...")) {
    app::ask_save_to_storage(session, state);
  }
  ui::end_popup();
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
  if (state.requested) {
    ImGui::OpenPopup(kSaveAsMenuId);
    state.requested = false;
    menu.anchor = std::exchange(menu.clicked, std::nullopt);
  }
  render_save_as_menu(session, state, menu.anchor);
  if (const auto answer = render_patch_save_dialog(
          "Save to Browser Storage", "Save", state.dialog, session)) {
    app::save_to_storage(session, *answer);
  }
#else
  (void)menu;
  if (state.requested) {
    state.requested = false;
    app::save_as(session);
  }
#endif
}

} // namespace ui
