#include "save_export_popups.hpp"

#include "app/save_actions.hpp"
#include "gui/components/menu_rows.hpp"
#include "platform/platform_config.hpp"
#include <imgui.h>
#include <utility>
#if defined(MEGATOY_PLATFORM_WEB)
#include "gui/patch_save_dialog.hpp"
#endif

namespace ui {

#if defined(MEGATOY_PLATFORM_WEB)
MenuRow download_row(const patches::PatchSession &session,
                     std::function<void(const std::string &)> download) {
  MenuRow menu{"Download"};
  menu.submenu = true;
  for (const auto &format : session.save_formats()) {
    menu.rows.push_back(
        {format.display_name(),
         [download, extension = format.extension] { download(extension); }});
  }
  return menu;
}

MenuRows save_as_rows(patches::PatchSession &session,
                      AppState::SaveAsState &state) {
  return {download_row(session,
                       [&session](const std::string &extension) {
                         app::download_current_patch(session, extension);
                       }),
          {"Save to Browser Storage...",
           [&session, &state] { app::ask_save_to_storage(session, state); }}};
}
#endif

void render_save_export_popups(patches::PatchSession &session,
                               AppState::SaveAsState &state,
                               SaveAsMenuPlace &menu) {
#if defined(MEGATOY_PLATFORM_WEB)
  constexpr const char *kSaveAsMenu = "##save_as_menu";
  if (std::exchange(state.requested, false)) {
    ImGui::OpenPopup(kSaveAsMenu);
    menu.anchor = std::exchange(menu.clicked, std::nullopt);
  }
  // Under the button that asked for it.
  if (menu.anchor) {
    ImGui::SetNextWindowPos(*menu.anchor);
  }
  if (ui::begin_popup(kSaveAsMenu)) {
    draw_menu_rows(save_as_rows(session, state));
    ui::end_popup();
  }
  if (const auto answer = render_patch_save_dialog(
          "Save to Browser Storage", "Save", state.dialog, session)) {
    app::save_to_storage(session, *answer);
  }
#else
  (void)menu;
  if (std::exchange(state.requested, false)) {
    app::save_as(session);
  }
#endif
}

} // namespace ui
