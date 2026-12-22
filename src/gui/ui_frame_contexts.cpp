#include "ui_frame_contexts.hpp"

#include "app/document_actions.hpp"
#include "app/drop_actions.hpp"
#include "app/library_actions.hpp"
#include "app/services.hpp"
#include "gui/gui_manager.hpp"
#include "gui/ui_context.hpp"
#include "midi/midi_backend.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <utility>

namespace ui::renderer_detail {

namespace {

FooterBarContext make_footer_bar_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {state.prefs, ctx.services.patch_session,
          ctx.services.audio_manager.load_meter(), state.open_sound_preferences,
          ctx.services.audio_manager.default_buffer_frames()};
}

/// The undo step opens on the document whose window is being drawn, which
/// the context names only once it exists; FrameContexts sets begin_history.
PatchEditorContext make_patch_editor_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {
      ctx.services.patch_session,
      ctx.services.audio_manager,
      state.prefs,
      [&ctx](patches::DocumentId id) -> DocumentUi & {
        return ctx.view.document_ui(id);
      },
      state.operator_clipboard,
      {},
      [&ctx]() { app::commit_change(ctx); },
      [&ctx](patches::DocumentId id) { app::activate_document(ctx, id); },
      [&ctx](patches::DocumentId id) { app::request_close_document(ctx, id); },
      state.reveal_document,
      ctx.view.editor_dock_id,
      ctx.view.save_as_menu};
}

PatchLabContext make_patch_lab_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {ctx.services.patch_session, state.prefs,
          [&ctx](const std::string &label, const std::string &merge_key) {
            app::begin_change(ctx, label, merge_key);
          },
          [&ctx]() { app::commit_change(ctx); },
          [&ctx](const std::filesystem::path &path,
                 AppState::DropState::ApplyPatch apply) {
            app::handle_drop_into(ctx, path, std::move(apply));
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
  MidiBackend::StatusInfo midi_status =
      ctx.midi
          ? ctx.midi->status()
          : MidiBackend::StatusInfo{.message = "MIDI backend unavailable."};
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
          ctx.midi->request_access();
        }
      },
      [&ctx]() { ctx.services.patch_session.sync_workspace(); },
      [&ctx](const std::filesystem::path &path) {
        app::request_workspace_folder_removal(ctx, path);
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
    : owner(&ctx), footer_bar(make_footer_bar_context(ctx)),
      patch_editor(make_patch_editor_context(ctx)),
      preferences(make_preferences_context(ctx)),
      midi_keyboard(make_midi_keyboard_context(ctx)),
      patch_lab(make_patch_lab_context(ctx)),
      waveform(make_waveform_context(ctx)) {
  patch_editor.begin_history = [&ctx, this](const std::string &label,
                                            const std::string &merge_key) {
    app::activate_document(ctx, patch_editor.document);
    app::begin_change(ctx, label, merge_key);
  };
  patch_editor.reload_from_disk = [&ctx](patches::DocumentId document,
                                         const ym2612::Patch &patch) {
    app::reload_from_disk(ctx, document, patch);
  };
  patch_editor.new_patch = [&ctx]() { app::new_patch(ctx); };
  patch_editor.history =
      [&ctx](patches::DocumentId document) -> app::History & {
    return ctx.services.histories[document];
  };
  patch_editor.undo = [&ctx](patches::DocumentId document) {
    app::activate_document(ctx, document);
    app::undo(ctx);
  };
  patch_editor.redo = [&ctx](patches::DocumentId document) {
    app::activate_document(ctx, document);
    app::redo(ctx);
  };
}

} // namespace ui::renderer_detail
