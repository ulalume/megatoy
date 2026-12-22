#pragma once

#include "app/history.hpp"
#include "audio/audio_manager.hpp"
#include "audio/spectrum_analyzer.hpp"
#include "patches/patch_session.hpp"
#include "patches/persistent_parse_cache.hpp"
#include "platform/std_file_system.hpp"
#include "preferences/preference_manager.hpp"
#include "system/path_service.hpp"
#include <cstdint>
#include <map>
#include <memory>

struct AppContext;
struct AppState;

struct AppServices {
  static constexpr std::uint32_t SampleRate = 44100;

  /// `transport` is what the app plays through, see AudioManager.
  explicit AppServices(std::unique_ptr<AudioTransport> transport);

  void initialize_app(AppState &state);
  void shutdown_app();

  platform::StdFileSystem file_system;
  megatoy::system::PathService path_service;
  PreferenceManager preference_manager;
  AudioManager audio_manager;
  std::unique_ptr<patches::PersistentParseCache> persistent_parse_cache;
  patches::PatchSession patch_session;
  /// Undo history, one per open document.
  std::map<patches::DocumentId, app::History> histories;
  audio::SpectrumAnalyzer spectrum_analyzer;

  /// The active document's undo history.
  app::History &history();
};

namespace app {

/// Offer the change log on a toast, once per version whether or not it is
/// taken up.
void announce_version_change(AppContext &ctx);

/// Hands the core, chip, note and performance settings of `prefs` to the
/// audio manager: all of them, or with `previous` those that differ from it.
void apply_audio_preferences(
    AudioManager &audio, const PreferenceManager::UIPreferences &prefs,
    const PreferenceManager::UIPreferences *previous = nullptr);

} // namespace app
