#pragma once

#include "audio/audio_manager.hpp"
#include "audio/spectrum_analyzer.hpp"
#include "history/history_manager.hpp"
#include "patches/patch_session.hpp"
#include "patches/persistent_parse_cache.hpp"
#include "platform/platform_services.hpp"
#include "preferences/preference_manager.hpp"
#include "system/path_service.hpp"
#include <cstdint>
#include <map>
#include <memory>

struct AppContext;
struct AppState;

struct AppServices {
  static constexpr std::uint32_t SampleRate = 44100;

  explicit AppServices(platform::PlatformServicesProvider &platform_services);

  void initialize_app(AppState &state);
  void shutdown_app();

  megatoy::system::PathService path_service;
  PreferenceManager preference_manager;
  AudioManager audio_manager;
  std::unique_ptr<patches::PersistentParseCache> persistent_parse_cache;
  patches::PatchSession patch_session;
  /// Undo history, one per open document.
  std::map<patches::DocumentId, history::HistoryManager> histories;
  audio::SpectrumAnalyzer spectrum_analyzer;

  /// The active document's undo history.
  history::HistoryManager &history();
  /// Drop the histories of documents that are no longer open.
  void prune_histories();
};

namespace app {

/**
 * Offer the change log once per version. A toast rather than a dialog: it is
 * a notice, not something the user asked for. The version is recorded before
 * the toast can be acted on, so ignoring it still counts as having been told.
 */
void announce_version_change(AppContext &ctx);

/// Hands the core, chip, note and performance settings of `prefs` to the
/// audio manager: all of them, or with `previous` those that differ from it.
void apply_audio_preferences(
    AudioManager &audio, const PreferenceManager::UIPreferences &prefs,
    const PreferenceManager::UIPreferences *previous = nullptr);

} // namespace app
