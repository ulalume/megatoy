#include "platform/platform_config.hpp"

#include "app/services.hpp"
#include "audio/audio_command.hpp"
#include "core/status.hpp"
#include "gui/envelope/envelope_curve.hpp"
#include "gui/frame_requests.hpp"
#include "gui/gui_manager.hpp"
#include "gui/input/history_shortcuts.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_renderer.hpp"
#include "gui/window_title.hpp"
#include "midi/midi_commands.hpp"
#include "midi/midi_input_manager.hpp"
#include "platform/frame_scheduler.hpp"
#include "platform/run_loop.hpp"
#include "update/release_provider.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "gui/input/touch.hpp"
#include "gui/os_file_drop.hpp"
#include "platform/web/web_files.hpp"
#include "platform/web/web_folder_import.hpp"
#include "platform/web/web_platform_services.hpp"
#include "system/path_service.hpp"
#include <emscripten.h>
#include <emscripten/html5.h>
#else
#include "platform/native/desktop_platform_services.hpp"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#endif
#include <algorithm>
#include <imgui.h>
#include <iostream>
#include <utility>

namespace {

struct MainLoop {
  ui::UiContext &context;
  platform::FrameScheduler frame_scheduler;
};

void draw_frame(ui::UiContext &ctx);

#if defined(MEGATOY_PLATFORM_WEB)
/// Set as the page shows again; the next frame looks at the sound.
bool page_shown_again = false;

/**
 * A phone stops a page's sound while it is hidden and may not let the same
 * player start again; a new one starts at the next touch. Fingers down as
 * the page hid are never heard lifting.
 */
bool on_visibility_change(int, const EmscriptenVisibilityChangeEvent *event,
                          void *) {
  if (event->hidden) {
    ui::touch::release_all();
  } else {
    page_shown_again = true;
  }
  return false;
}

bool sound_is_running() {
  return EM_ASM_INT({ return Module['megatoyAudio'].playing() ? 1 : 0; });
}
#endif

bool run_frame(MainLoop &loop) {
  auto &ctx = loop.context;
  auto &services = ctx.services;

  if (ctx.gui.take_close_request() || ctx.state.exit_requested) {
    const auto confirmation =
        patches::exit_confirmation(services.patch_session);
    if (!confirmation.show_unsaved_changes_dialog) {
      return false;
    }
    ctx.state.confirmation_state = confirmation;
    ctx.state.exit_requested = false;
  }

  constexpr std::uint64_t kSignalTailFrames = AppServices::SampleRate / 10;
  // The waveform moves while there is sound; anything else that moves on its
  // own asked for the next frame while the last was drawn.
  const auto display_is_live = [&] {
    return (ctx.state.prefs.show_waveform &&
            services.audio_manager.scope_buffer().signal_within(
                kSignalTailFrames)) ||
           ui::drawing_wanted();
  };

#if defined(MEGATOY_PLATFORM_WEB)
  // The browser calls this at every display refresh. A frame not due yet is
  // skipped, and the canvas keeps showing the last one.
  const bool received_event = ctx.gui.poll_events();
  if (std::exchange(page_shown_again, false) && !sound_is_running()) {
    services.audio_manager.reopen_device();
  }
  const auto frame_started = platform::FrameScheduler::Clock::now();
  if (loop.frame_scheduler
          .wait_before_frame(frame_started, false,
                             received_event || display_is_live())
          .count() > 0) {
    return true;
  }
#else
  const auto wait = loop.frame_scheduler.wait_before_frame(
      platform::FrameScheduler::Clock::now(), ctx.gui.is_minimized(),
      display_is_live());
  const bool received_event =
      ctx.gui.poll_events(static_cast<int>(wait.count()));
  const auto frame_started = platform::FrameScheduler::Clock::now();
#endif
  if (received_event) {
    loop.frame_scheduler.note_interaction(frame_started);
  }
  loop.frame_scheduler.note_frame_started(frame_started);

  draw_frame(ctx);
  return true;
}

#if !defined(MEGATOY_PLATFORM_WEB)
/**
 * Draws a frame while the window is being resized. macOS keeps the main loop
 * waiting in its own until the resize ends, and SDL calls this from there,
 * on the main thread, for each step of it.
 */
bool draw_while_resizing(void *ctx, SDL_Event *event) {
  if (event->type == SDL_EVENT_WINDOW_EXPOSED && event->window.data1 == 1) {
    draw_frame(*static_cast<ui::UiContext *>(ctx));
  }
  return true;
}
#endif

/// Everything of a frame after its events are in. Not again inside itself:
/// a resize step can arrive from an event loop a frame runs, such as a
/// native dialog's.
void draw_frame(ui::UiContext &ctx) {
  static bool drawing = false;
  if (drawing) {
    return;
  }
  drawing = true;
  struct Done {
    bool &flag;
    ~Done() { flag = false; }
  } done{drawing};

  auto &services = ctx.services;
  auto &prefs = ctx.state.prefs;

  ctx.midi->poll();
  if (auto ports = ctx.midi->take_changed_ports()) {
    ctx.state.connected_midi_inputs = std::move(*ports);
  }

  ctx.gui.begin_frame(prefs.show_waveform);
  ui::handle_history_shortcuts(ctx);
  // The envelope graphs are drawn at this note. Pushed in before the frame
  // rather than compared against the saved preferences after it, because the
  // frame that changes the setting is the last one an idle app draws: read
  // afterwards, the graph would keep the old note until something else moved.
  ui::envelope::set_reference_midi_note(prefs.envelope_reference_midi_note);
  ui::render_all(ctx);
  const auto &saved_prefs = services.preference_manager.ui_preferences();
  app::apply_audio_preferences(services.audio_manager, prefs, &saved_prefs);
  // Reopening the device has to happen here rather than through the audio
  // command queue: that queue is drained by the device's own callback.
  if (prefs.audio_buffer_frames != saved_prefs.audio_buffer_frames &&
      !services.audio_manager.set_buffer_frames(prefs.audio_buffer_frames)) {
    if (services.audio_manager.is_running()) {
      megatoy::status::error(
          "Audio device would not reopen at that buffer size.");
    } else {
      megatoy::status::error(
          "Audio device unavailable -- megatoy is running without sound.",
          megatoy::status::lasts::kUntilClosed);
    }
    // Show the size the device is actually using.
    prefs.audio_buffer_frames = services.audio_manager.buffer_frames();
  }
  services.preference_manager.set_ui_preferences(prefs);
  ctx.gui.end_frame();
}

} // namespace

#if defined(MEGATOY_PLATFORM_WEB)
// The web build returns from main() with the loop still registered, so
// everything the frames touch must outlive main: page lifetime, never
// destroyed.
#define MEGATOY_APP_STORAGE static
#else
#define MEGATOY_APP_STORAGE
#endif

int main(int argc, char *argv[]) {
#if defined(MEGATOY_PLATFORM_WEB)
  MEGATOY_APP_STORAGE platform::web::WebPlatformServices platform_services;
#else
  DesktopPlatformServices platform_services;
#endif

  update::set_release_info_provider(platform_services.release_info_provider());

  MEGATOY_APP_STORAGE AppServices services(platform_services);
  MEGATOY_APP_STORAGE AppState state;
  services.initialize_app(state);

  MEGATOY_APP_STORAGE GuiManager gui(services.preference_manager);
  if (gui.initialize("megatoy", 1000, 700)) {
    gui.sync_imgui_ini();
  } else {
    std::cerr << "GUI manager failed to start; shutting down" << std::endl;
  }
  MEGATOY_APP_STORAGE ui::ViewState view;
  MEGATOY_APP_STORAGE ui::UiContext context{{services, state}, gui, view};
  app::announce_version_change(context);

  // Lambdas cannot capture statics on the web build; a reference with
  // automatic storage duration is capturable on both platforms.
  AppServices &services_ref = services;

#if defined(MEGATOY_PLATFORM_WEB)
  // Folders dragged onto the page are imported into persistent storage.
  platform::web::set_drop_import_handler(
      [&services_ref](platform::web::FolderImportResult result) {
        auto &services = services_ref;
        if (result.cancelled) {
          return;
        }
        if (!result.ok) {
          megatoy::status::error("Folder drop failed: " + result.error);
          return;
        }
        if (services.preference_manager.add_workspace_folder(result.path)) {
          services.patch_session.sync_workspace();
          megatoy::status::success(platform::import_pipeline::import_summary(
              result.folder_name, result.file_count,
              result.filtered_count + result.validation_failures.size()));
        } else {
          megatoy::status::warning("\"" + result.folder_name +
                                   "\" is already in the workspace.");
        }
      });
  // Files dropped onto the page reach the places under the pointer as the
  // window's own drop events do.
  platform::web::set_file_drop_handler(
      {[] { ui::os_file_drop::moved(); },
       [](const std::vector<std::filesystem::path> &files) {
         for (const auto &file : files) {
           ui::os_file_drop::add(file);
         }
         ui::os_file_drop::complete();
       }});
  platform::web::install_drop_import(
      megatoy::system::PathService::web_storage_root());
  emscripten_set_visibilitychange_callback(nullptr, true, on_visibility_change);
#endif

  MEGATOY_APP_STORAGE MidiInputManager midi(
      platform_services.create_midi_backend());
  // Performance messages go straight from the driver's thread to the audio
  // thread, so their timing does not depend on how fast the UI is drawing.
  midi.set_note_sink([&services_ref](const MidiMessage &message) {
    auto &services = services_ref;
    for (const auto &command : midi_commands::from_message(message)) {
      services.audio_manager.submit_from_midi(command);
    }
  });
  midi.init();
  context.midi = &midi;

  MEGATOY_APP_STORAGE MainLoop loop{context, {}};

#if !defined(MEGATOY_PLATFORM_WEB)
  SDL_AddEventWatch(draw_while_resizing, &context);
#endif
  platform::run_main_loop(loop, run_frame);
#if defined(MEGATOY_PLATFORM_WEB)
  // The loop is registered and the app lives in static storage; the page
  // closing is the only shutdown.
  return 0;
#else
  services.shutdown_app();
  gui.shutdown();
  std::cout << "Goodbye!\n";
  return 0;
#endif
}
