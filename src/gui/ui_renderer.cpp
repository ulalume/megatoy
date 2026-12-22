#include "ui_renderer.hpp"
#include "platform/platform_config.hpp"

#include "app/document_actions.hpp"
#include "app/drop_actions.hpp"
#include "app/frame.hpp"
#include "app/library_undo.hpp"
#include "app/services.hpp"
#include "gui/components/confirmation_dialog.hpp"
#include "gui/components/folder_scan_dialog.hpp"
#include "gui/components/main_menu.hpp"
#include "gui/components/patch_drop.hpp"
#include "gui/components/patch_selector.hpp"
#include "gui/components/status_toasts.hpp"
#include "gui/components/view_patch_drop.hpp"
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
#include "midi/midi_backend.hpp"
#include "ui_frame_contexts.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "platform/web/web_files.hpp"
#endif
#include <cassert>
#include <imgui.h>
#include <string>
#include <utility>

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

using namespace renderer_detail;

void render_all(UiContext &ctx) {
  static FrameContexts contexts(ctx);
  // The cache is only valid for the UiContext it captured.
  assert(contexts.owner == &ctx);

  app::begin_frame(ctx);
  ctx.view.prune_documents([&ctx](patches::DocumentId id) {
    return ctx.services.patch_session.find_document(id) != nullptr;
  });

  // Per-frame values; everything else in the contexts is stable references.
  {
    MidiBackend::StatusInfo status =
        ctx.midi
            ? ctx.midi->status()
            : MidiBackend::StatusInfo{.message = "MIDI backend unavailable."};
    contexts.preferences.midi_status_message = std::move(status.message);
    contexts.preferences.show_web_midi_button = status.show_enable_button;
    contexts.preferences.web_midi_button_disabled =
        status.enable_button_disabled;
  }

#if defined(MEGATOY_PLATFORM_WEB)
  platform::web::deliver_staged_files();
#endif
  os_file_drop::submit_source();
  render_main_menu(ctx);
  render_footer_bar(contexts.footer_bar);
  render_patch_drop_feedback(ctx);
  render_confirmation_dialog(ctx);
  render_patch_duplicate_dialog(ctx);
#if defined(MEGATOY_PLATFORM_WEB)
  render_folder_import_ui();
  render_folder_delete_ui();
  render_awaited_flush_ui();
#else
  render_folder_scan_dialog();
#endif
  render_patch_editors(contexts.patch_editor, ctx.state.save_as_state);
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
  static const PanelTitle preferences(PREFERENCES_ICON, PREFERENCES_TITLE);
  static const PanelTitle soft_keyboard(SOFT_KEYBOARD_ICON,
                                        SOFT_KEYBOARD_TITLE);
  static const PanelTitle patch_lab(PATCH_LAB_ICON, PATCH_LAB_TITLE);
  static const PanelTitle waveform(WAVEFORM_ICON, WAVEFORM_TITLE);
  window_chrome::keep_leading_room();
  render_patch_selector(library.get(), ctx);
  // Preferences keeps its icon alone, at the window's top right.
  render_preferences_window(preferences.icon.c_str(), contexts.preferences);
  render_midi_keyboard(soft_keyboard.get(), contexts.midi_keyboard);
  render_patch_lab(patch_lab.get(), contexts.patch_lab, ctx.view.patch_lab);
  render_waveform(waveform.get(), contexts.waveform);
  render_patch_editor_tab_buttons(contexts.patch_editor);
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
  window_chrome::end_frame();

  handle_close_shortcut(ctx);
  handle_new_shortcut(ctx);
  const auto &active = ctx.services.patch_session.active_document();
  ctx.gui.set_window_title(
      app_window_title(document_label(active), active.is_modified()));
  app::end_frame(ctx);
}

} // namespace ui
