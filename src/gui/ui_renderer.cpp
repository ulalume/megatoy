#include "ui_renderer.hpp"

#include "app/document_actions.hpp"
#include "app/drop_actions.hpp"
#include "app/frame.hpp"
#include "app/library_undo.hpp"
#include "app/services.hpp"
#include "gui/components/confirmation_dialog.hpp"
#include "gui/components/folder_scan_dialog.hpp"
#include "gui/components/footer_bar.hpp"
#include "gui/components/main_menu.hpp"
#include "gui/components/midi_keyboard.hpp"
#include "gui/components/modal.hpp"
#include "gui/components/patch_drop.hpp"
#include "gui/components/patch_editor.hpp"
#include "gui/components/patch_editor_tabs.hpp"
#include "gui/components/patch_lab_window.hpp"
#include "gui/components/patch_selector.hpp"
#include "gui/components/settings_dialog.hpp"
#include "gui/components/status_toasts.hpp"
#include "gui/components/view_patch_drop.hpp"
#include "gui/components/waveform.hpp"
#include "gui/gui_manager.hpp"
#include "gui/input/document_shortcuts.hpp"
#include "gui/layouts.hpp"
#include "gui/os_file_drop.hpp"
#include "gui/patch_save_dialog.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/ui_context.hpp"
#include "gui/web_storage_dialogs.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#if defined(__EMSCRIPTEN__)
#include "web/files.hpp"
#endif
#include <imgui.h>
#include <string>

namespace ui {
namespace {

void render_save_export_popup_host(UiContext &ctx) {
  ImGuiWindowFlags flags =
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs |
      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings |
      ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar;
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->Pos);
  ImGui::SetNextWindowSize(ImVec2(0, 0));
  if (ImGui::Begin("##save_export_popup_host", nullptr, flags)) {
    render_save_export_popups(ctx.services.patch_session,
                              ctx.state.save_as_state, ctx.view.save_as_menu);
  }
  ImGui::End();
}

} // namespace

void render_all(UiContext &ctx) {
  app::begin_frame(ctx);
  ctx.view.prune_documents([&ctx](patches::DocumentId id) {
    return ctx.services.patch_session.find_document(id) != nullptr;
  });

#if defined(__EMSCRIPTEN__)
  web::deliver_staged_files();
#endif
  os_file_drop::submit_source();
  render_main_menu(ctx);
  render_footer_bar(ctx);
  render_patch_drop_feedback(ctx);
  render_patch_duplicate_dialog(ctx);
  // The dialogs Settings leads to stand over it while it is open.
  const bool over_settings = begin_settings_dialog(ctx);
  render_confirmation_dialog(ctx);
#if defined(__EMSCRIPTEN__)
  render_folder_import_ui();
  render_awaited_flush_ui();
#else
  render_folder_scan_dialog();
#endif
  if (over_settings) {
    end_modal();
  }
  render_patch_editors(ctx);
  // Each panel's title in full and as its icon alone, for a narrow window.
  struct PanelTitle {
    std::string full;
    std::string icon;
    PanelTitle(const char *icon_glyph, const char *title,
               const char *id = nullptr)
        : full(panel_window_title(icon_glyph, title, false, id)),
          icon(panel_window_title(icon_glyph, title, true, id)) {}
    const char *get() const {
      return (layouts::window_is_narrow() ? icon : full).c_str();
    }
  };
  static const PanelTitle library(LIBRARY_ICON, LIBRARY_TITLE, LIBRARY_ID);
  static const PanelTitle soft_keyboard(SOFT_KEYBOARD_ICON,
                                        SOFT_KEYBOARD_TITLE);
  static const PanelTitle patch_lab(PATCH_LAB_ICON, PATCH_LAB_TITLE);
  static const PanelTitle waveform(WAVEFORM_ICON, WAVEFORM_TITLE);
  window_chrome::keep_leading_room();
  if (layouts::take_column_dragged_shut()) {
    ctx.state.prefs.show_patch_selector = false;
    ctx.state.prefs.show_waveform = false;
  }
  render_patch_selector(library.get(), ctx);
  render_midi_keyboard(soft_keyboard.get(), ctx);
  render_patch_lab(patch_lab.get(), ctx);
  render_waveform(waveform.get(), ctx);
  render_patch_editor_tab_buttons(ctx);
  window_chrome::keep_trailing_room();
  if (const auto drop = take_view_patch_drop()) {
    if (const auto *entry =
            ctx.services.patch_session.find_entry(drop->entry_path)) {
      if (const auto document = app::open_entry(ctx, *entry, /*pinned=*/true,
                                                /*reuse_preview=*/false)) {
        ctx.view.document_ui(*document).dock_target = drop->dock_id;
      }
    }
  }

  render_save_export_popup_host(ctx);
  // Files let go where nothing takes them open in the editor.
  for (const auto &path : os_file_drop::take()) {
    app::handle_drop(ctx, path);
  }
  app::check_undo_offer(ctx.services.patch_session);
  render_status_toasts();
  layouts::draw_column_divider();
  window_chrome::end_frame();

  handle_close_shortcut(ctx);
  handle_new_shortcut(ctx);
  const auto &active = ctx.services.patch_session.active_document();
  ctx.gui.set_window_title(
      app_window_title(document_label(active), active.is_modified()));
  app::end_frame(ctx);
}

} // namespace ui
