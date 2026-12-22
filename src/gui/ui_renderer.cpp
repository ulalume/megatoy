#include "ui_renderer.hpp"
#include "platform/platform_config.hpp"

#include "app/document_actions.hpp"
#include "app/drop_actions.hpp"
#include "app/library_undo.hpp"
#include "app/services.hpp"
#include "gui/components/folder_scan_dialog.hpp"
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
#include "midi/midi_input_manager.hpp"
#include "ui_frame_contexts.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "platform/web/web_files.hpp"
#endif
#include <cassert>
#include <chrono>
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

/// Drops what closed documents kept.
void prune_closed_documents(UiContext &ctx) {
  const auto is_open = [&ctx](patches::DocumentId id) {
    return ctx.services.patch_session.find_document(id) != nullptr;
  };
  ctx.services.prune_histories();
  std::erase_if(ctx.state.disk_versions, [&is_open](const auto &version) {
    return !is_open(version.first);
  });
  ctx.view.prune_documents(is_open);
}

void render_all(UiContext &ctx) {
  static FrameContexts contexts(ctx);
  // The cache is only valid for the UiContext it captured.
  assert(contexts.owner == &ctx);

  prune_closed_documents(ctx);
  ctx.services.patch_session.pin_modified_documents();

  const auto now = std::chrono::steady_clock::now();
  const bool periodic_check = now >= ctx.state.next_workspace_check;
  if (periodic_check) {
    ctx.state.next_workspace_check = now + std::chrono::seconds(2);
    if (ctx.services.preference_manager.refresh_workspace_availability()) {
      ctx.services.patch_session.sync_workspace();
    }
  }

  app::follow_outside_changes(ctx, periodic_check);

  // Per-frame values; everything else in the contexts is stable references.
  {
    MidiInputManager::StatusInfo status =
        ctx.midi ? ctx.midi->status()
                 : MidiInputManager::StatusInfo{
                       .message = "MIDI backend unavailable."};
    contexts.preferences.midi_status_message = std::move(status.message);
    contexts.preferences.show_web_midi_button = status.show_enable_button;
    contexts.preferences.web_midi_button_disabled =
        status.enable_button_disabled;
  }

#if defined(MEGATOY_PLATFORM_WEB)
  platform::web::deliver_staged_files();
#endif
  os_file_drop::submit_source();
  render_main_menu(contexts.main_menu);
  render_footer_bar(contexts.footer_bar);
  render_patch_drop_feedback(contexts.patch_drop);
  render_confirmation_dialog(contexts.confirmation);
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
  render_patch_selector(library.get(), contexts.patch_selector);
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
  if (auto dropped = os_file_drop::take(); !dropped.empty()) {
    auto env = make_drop_environment(ctx);
    for (const auto &path : dropped) {
      drop_actions::handle_drop(env, path);
    }
  }
  app::check_undo_offer(ctx.services.patch_session);
  render_status_toasts();
  window_chrome::end_frame();

  handle_close_shortcut(ctx);
  handle_new_shortcut(ctx);
  auto &session = ctx.services.patch_session;
  session.apply_patch_to_audio_if_changed();
  session.remember_open_documents();
  const auto &active = session.active_document();
  ctx.gui.set_window_title(
      app_window_title(document_label(active), active.is_modified()));
}

} // namespace ui
