#include "app/frame.hpp"

#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "formats/patch_url.hpp"
#include "platform/host.hpp"
#include "platform/platform_config.hpp"
#include <chrono>

namespace app {

void begin_frame(AppContext &ctx) {
  auto &session = ctx.services.patch_session;
  const auto is_closed = [&session](const auto &entry) {
    return session.find_document(entry.first) == nullptr;
  };
  std::erase_if(ctx.services.histories, is_closed);
  std::erase_if(ctx.state.operator_edits, is_closed);
  session.pin_modified_documents();

  const auto now = std::chrono::steady_clock::now();
  const bool periodic_check = now >= ctx.state.next_workspace_check;
  if (periodic_check) {
    ctx.state.next_workspace_check = now + std::chrono::seconds(2);
    if (ctx.services.preference_manager.refresh_workspace_availability()) {
      session.sync_workspace();
    }
  }
  follow_outside_changes(ctx, periodic_check);
}

void end_frame(AppContext &ctx) {
  auto &[services, state] = ctx;
  services.patch_player.update();
  // Not while a control is held: browsers limit how often the address changes.
  const auto &document = services.patch_session.active_document();
  if ((state.told_patch != document.patch() ||
       state.told_source != document.source()) &&
      !services.history().is_editing(document)) {
    if (platform::is_web()) {
      platform::host::set_page_address(
          {formats::patch_url::build_query(document.patch()),
           services.patch_session.remembered_path(document)});
    }
    state.told_patch = document.patch();
    state.told_source = document.source();
  }
  services.patch_session.remember_open_documents();

  auto &audio = services.audio_manager;
  auto &prefs = state.prefs;
  const auto &saved = services.preference_manager.ui_preferences();
  apply_audio_preferences(audio, prefs, &saved);
  // Reopening the device has to happen here rather than through the audio
  // command queue: that queue is drained by the device's own callback.
  if (prefs.audio_buffer_frames != saved.audio_buffer_frames &&
      !audio.set_buffer_frames(prefs.audio_buffer_frames)) {
    if (audio.is_running()) {
      megatoy::status::error(
          "Audio device would not reopen at that buffer size.");
    } else {
      megatoy::status::error(
          "Audio device unavailable -- megatoy is running without sound.",
          megatoy::status::lasts::kUntilClosed);
    }
    // Show the size the device is actually using.
    prefs.audio_buffer_frames = audio.buffer_frames();
  }
  services.preference_manager.set_ui_preferences(prefs);
}

} // namespace app
