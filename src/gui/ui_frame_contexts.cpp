#include "ui_frame_contexts.hpp"

#include "app/drop_actions.hpp"
#include "app/library_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "gui/save_export_actions.hpp"
#include "gui/ui_context.hpp"
#include "midi/midi_input_manager.hpp"
#include "patch_actions.hpp"
#include "platform/platform_config.hpp"
#include "system/file_manager.hpp"
#include "ui_document_flows.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "platform/web/web_workspace_download.hpp"
#endif
#include <filesystem>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace ui::renderer_detail {

drop_actions::Environment make_drop_environment(AppContext &ctx) {
  return {
      ctx.services, ctx.state,
      [&ctx](const ym2612::Patch &patch, const std::filesystem::path &path) {
        patch_actions::open_dropped_patch(ctx, patch, path);
      }};
}

namespace {

DocumentUi &active_document_ui(UiContext &ctx) {
  return ctx.view.document_ui(ctx.services.patch_session.active_document_id());
}

MainMenuContext make_main_menu_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {
      [&ctx]() -> history::HistoryManager & { return ctx.services.history(); },
      ctx.gui,
      ctx.services.preference_manager,
      state.prefs,
      state.open_add_folder_dialog,
#if defined(MEGATOY_PLATFORM_WEB)
      [&ctx]() { request_files_import(ctx); },
#else
      {},
#endif
      [&ctx]() { ctx.services.patch_session.sync_workspace(); },
      [&ctx](const std::filesystem::path &path) {
        request_workspace_folder_removal(ctx, path);
      },
      ctx.services.patch_session,
      state.save_as_state,
      [&ctx]() { ctx.services.history().undo(ctx); },
      [&ctx]() { ctx.services.history().redo(ctx); },
      [&ctx]() -> OperatorEditState & {
        return active_document_ui(ctx).operator_edit;
      },
      state.operator_clipboard,
      [&ctx](const std::string &label) {
        // Empty merge key: two operator commands in a row stay two
        // separate undo steps.
        patch_actions::begin_change(ctx, label, {});
      },
      [&ctx]() { patch_actions::commit_change(ctx); },
      [&ctx]() { patch_actions::new_patch(ctx); },
      [&ctx]() {
        request_close_document(ctx,
                               ctx.services.patch_session.active_document_id());
      },
      [&ctx](const std::string &message, std::function<void()> proceed) {
        ctx.state.danger_confirmation_state.request_merge_folders(
            message, std::move(proceed));
      },
      state.open_preferences,
      state.open_change_log,
      state.exit_requested};
}

FooterBarContext make_footer_bar_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {state.prefs, ctx.services.patch_session,
          ctx.services.audio_manager.load_meter(), state.open_sound_preferences,
          ctx.services.audio_manager.default_buffer_frames()};
}

PatchDropContext make_patch_drop_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {state.drop_state,
          [&ctx]() { drop_actions::cancel_selection(ctx.state.drop_state); },
          [&ctx](size_t index) {
            auto env = make_drop_environment(ctx);
            drop_actions::apply_selection(env, index);
          }};
}

ConfirmationDialogContext make_confirmation_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {state.confirmation_state,
          state.danger_confirmation_state,
          state.text_prompt_state,
          state.new_patch_prompt_state,
          [&ctx](patches::DocumentId id) { close_document_now(ctx, id); },
          [&ctx](patches::DocumentId id) { save_and_close_document(ctx, id); },
          [&ctx](patches::DocumentId id) {
            patch_actions::reveal_document(ctx, id);
          },
          [&ctx]() {
            ctx.state.exit_requested = true;
            ctx.services.patch_session.mark_all_clean();
          },
          [&ctx](patches::DocumentId id) { save_and_exit(ctx, id); }};
}

/// The undo step opens on the document whose window is being drawn, which
/// the context names only once it exists; FrameContexts sets begin_history.
PatchEditorContext make_patch_editor_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {ctx.services.patch_session,
          ctx.services.audio_manager,
          state.prefs,
          [&ctx](patches::DocumentId id) -> DocumentUi & {
            return ctx.view.document_ui(id);
          },
          state.disk_versions,
          state.operator_clipboard,
          {},
          [&ctx]() { patch_actions::commit_change(ctx); },
          [&ctx](patches::DocumentId id) {
            patch_actions::activate_document(ctx, id);
          },
          [&ctx](patches::DocumentId id) { request_close_document(ctx, id); },
          state.reveal_document,
          ctx.view.editor_dock_id,
          ctx.view.save_as_menu};
}

PatchLabContext make_patch_lab_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {ctx.services.patch_session, state.prefs,
          [&ctx](const std::string &label, const std::string &merge_key) {
            patch_actions::begin_change(ctx, label, merge_key);
          },
          [&ctx]() { patch_actions::commit_change(ctx); },
          [&ctx](const std::filesystem::path &path,
                 drop_actions::ApplyPatchFn apply) {
            auto env = make_drop_environment(ctx);
            drop_actions::handle_drop_into(env, path, std::move(apply));
          }};
}

PatchSelectorContext make_patch_selector_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {
      ctx.services.patch_session.repository(), ctx.services.patch_session,
      state.prefs,
      [&ctx](const patches::PatchEntry &entry, bool pinned) {
        patch_actions::open_entry(ctx, entry, pinned);
      },
      // No file manager exists in a browser; the context menu keys off
      // the callback's absence.
      megatoy::platform::is_desktop()
          ? megatoy::system::reveal_in_file_manager
          : std::function<void(const std::filesystem::path &)>{},
#if defined(MEGATOY_PLATFORM_WEB)
      [&ctx](const patches::PatchEntry &entry) {
        if (platform::web::download_workspace_path(
                ctx.services.path_service.file_system(), entry.full_path)) {
          megatoy::status::success("Download started.");
        } else {
          megatoy::status::error("Failed to prepare download.");
        }
      },
      [&ctx](const patches::PatchEntry &entry, const std::string &extension) {
        download_patch_entry(ctx, entry, extension);
      },
      [&ctx](const std::string &extension) {
        download_current_patch(ctx.services.patch_session, extension);
      },
#else
      {},
      {},
      {},
#endif
      [&ctx]() { trigger_save(ctx.services.patch_session); },
      [&ctx]() { ctx.state.save_as_state.requested = true; },
#if defined(MEGATOY_PLATFORM_WEB)
      [&ctx]() { ctx.state.save_as_state.to_storage_requested = true; },
#else
      {},
#endif
      [&ctx]() { ctx.state.open_add_folder_dialog = true; },
#if defined(MEGATOY_PLATFORM_WEB)
      [&ctx]() { request_files_import(ctx); },
#else
      {},
#endif
      [&ctx](const std::filesystem::path &path) {
        return ctx.services.preference_manager.workspace_folder_is_protected(
            path);
      },
      [&ctx](const std::filesystem::path &path) {
        request_workspace_folder_removal(ctx, path);
      },
      [&ctx](const patches::PatchEntry &entry) {
        request_patch_rename(ctx, entry);
      },
      [&ctx](const patches::PatchEntry &entry) {
        request_patch_deletion(ctx, entry);
      },
      [&ctx](const patches::PatchEntry &entry,
             const patches::PatchEntry &destination) {
        request_patch_move(ctx, entry, destination);
      },
      [&ctx](const patches::PatchEntry &entry,
             const patches::PatchEntry &destination) {
        request_patch_copy(ctx, entry, destination);
      },
      [&ctx](const std::vector<std::filesystem::path> &files,
             const patches::PatchEntry &destination) {
        request_files_copy(ctx, files, destination);
      },
      [&ctx](const patches::PatchEntry &entry) {
        request_patch_duplicate(ctx, entry);
      },
      [&ctx](const std::filesystem::path &folder) {
        request_new_patch(ctx, folder);
      },
      [&ctx](const std::filesystem::path &folder) {
        request_new_folder(ctx, folder);
      }};
}

MidiKeyboardContext make_midi_keyboard_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {
      state.prefs,
      state.input_state,
      ctx.view.midi_keyboard,
      [&ctx](ym2612::Note note, uint8_t velocity) {
        return ctx.services.patch_session.note_on(note, velocity,
                                                  ctx.state.prefs);
      },
      [&ctx](ym2612::Note note) {
        return ctx.services.audio_manager.submit(
            audio::AudioCommand::note_off(note));
      },
      [&ctx](const ym2612::Note &note) {
        return ctx.services.audio_manager.note_sounding(note);
      },
  };
}

PreferencesContext make_preferences_context(UiContext &ctx) {
  auto &state = ctx.state;
  MidiInputManager::StatusInfo midi_status =
      ctx.midi ? ctx.midi->status()
               : MidiInputManager::StatusInfo{.message =
                                                  "MIDI backend unavailable."};
  return {
      ctx.services.preference_manager,
      state.prefs,
      state.open_add_folder_dialog,
      state.open_sound_preferences,
      state.open_preferences,
      state.connected_midi_inputs,
      midi_status.message,
      midi_status.show_enable_button,
      midi_status.enable_button_disabled,
      [&ctx]() {
        if (ctx.midi) {
          ctx.midi->request_web_midi_access();
        }
      },
      [&ctx]() { ctx.services.patch_session.sync_workspace(); },
      [&ctx](const std::filesystem::path &path) {
        request_workspace_folder_removal(ctx, path);
      },
      [&ctx](ui::styles::ThemeId theme_id) { ctx.gui.set_theme(theme_id); },
      [&ctx](float preference) { ctx.gui.apply_ui_scale(preference); },
      ctx.gui.supports_custom_header()
          ? std::function<void(bool)>([&ctx](bool system_title_bar) {
              ctx.gui.use_system_title_bar(system_title_bar);
            })
          : std::function<void(bool)>(),
      ctx.services.audio_manager.default_buffer_frames(),
      ctx.gui.display_scale(),
  };
}

WaveformContext make_waveform_context(UiContext &ctx) {
  return {
      ctx.state.prefs,
      ctx.services.audio_manager.scope_buffer(),
      ctx.services.spectrum_analyzer,
      ctx.services.audio_manager.sample_rate(),
      [&ctx]() { return ctx.services.audio_manager.sounding_notes(); },
  };
}

} // namespace

FrameContexts::FrameContexts(UiContext &ctx)
    : owner(&ctx), main_menu(make_main_menu_context(ctx)),
      footer_bar(make_footer_bar_context(ctx)),
      patch_drop(make_patch_drop_context(ctx)),
      confirmation(make_confirmation_context(ctx)),
      patch_editor(make_patch_editor_context(ctx)),
      patch_selector(make_patch_selector_context(ctx)),
      preferences(make_preferences_context(ctx)),
      midi_keyboard(make_midi_keyboard_context(ctx)),
      patch_lab(make_patch_lab_context(ctx)),
      waveform(make_waveform_context(ctx)) {
  if (!main_menu_is_native()) {
    patch_selector.menu_button = [this](float size) {
      render_main_menu_button(main_menu, size);
    };
    patch_selector.menu_tab_button = [this](ImGuiDockNode *node) {
      render_main_menu_tab_button(main_menu, node);
    };
  }
  patch_editor.begin_history = [&ctx, this](const std::string &label,
                                            const std::string &merge_key) {
    patch_actions::activate_document(ctx, patch_editor.document);
    patch_actions::begin_change(ctx, label, merge_key);
  };
  patch_editor.reload_from_disk = [&ctx](patches::DocumentId document,
                                         const ym2612::Patch &patch) {
    patch_actions::reload_from_disk(ctx, document, patch);
  };
  patch_editor.new_patch = [&ctx]() { patch_actions::new_patch(ctx); };
  patch_editor.history =
      [&ctx](patches::DocumentId document) -> history::HistoryManager & {
    return ctx.services.histories[document];
  };
  patch_editor.undo = [&ctx](patches::DocumentId document) {
    patch_actions::activate_document(ctx, document);
    ctx.services.histories[document].undo(ctx);
  };
  patch_editor.redo = [&ctx](patches::DocumentId document) {
    patch_actions::activate_document(ctx, document);
    ctx.services.histories[document].redo(ctx);
  };
}

} // namespace ui::renderer_detail
