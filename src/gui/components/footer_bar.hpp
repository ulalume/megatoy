#pragma once

#include "audio/load_meter.hpp"
#include "patches/patch_session.hpp"
#include "preferences/preference_manager.hpp"

namespace ui {

struct FooterBarContext {
  PreferenceManager::UIPreferences &ui_prefs;
  patches::PatchSession &patch_session;
  /// What the load graph plots.
  const audio::LoadMeter &audio_load;
  /// Raised by the graph's menu to bring up the Sound preferences.
  bool &open_sound_preferences;
  /// Frames the audio device uses when the buffer preference is unset.
  int default_audio_buffer_frames = 0;
};

/**
 * Switches `panel`, the soft keyboard's or Patch Lab's, which share one
 * place: showing one hides the other.
 */
void toggle_shared_footer_panel(PreferenceManager::UIPreferences &prefs,
                                bool &panel);

/// The bar along the bottom of the window. Submitted before the dock space
/// is laid out in the next frame, which it takes its height from.
void render_footer_bar(FooterBarContext &context);

} // namespace ui
