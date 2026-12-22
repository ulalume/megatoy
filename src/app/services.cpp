#include "app/services.hpp"

#include "app/context.hpp"
#include "app/file_prompts.hpp"
#include "core/status.hpp"
#include "patches/background_folder_scan.hpp"
#include "platform/platform_config.hpp"
#include "project_info.hpp"
#include "update/changelog_gate.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "platform/web/web_patch_url.hpp"
#endif
#include <algorithm>
#include <optional>
#include <string>

namespace {

std::unique_ptr<patches::PersistentParseCache> load_persistent_parse_cache() {
  auto cache = std::make_unique<patches::PersistentParseCache>();
#if defined(MEGATOY_PLATFORM_WEB)
  cache->load(megatoy::system::PathService::web_storage_root() /
              ".parse-cache.json");
#else
  cache->load(
      megatoy::system::PathService::preferences_file_path().parent_path() /
      "parse_cache.json");
#endif
  return cache;
}

} // namespace

AppServices::AppServices(platform::PlatformServicesProvider &platform_services)
    : path_service(platform_services.file_system()),
      preference_manager(path_service),
      audio_manager(platform_services.create_audio_transport()),
      persistent_parse_cache(load_persistent_parse_cache()),
      patch_session(path_service, preference_manager, audio_manager,
                    persistent_parse_cache.get()),
      spectrum_analyzer(2048) {
  if (megatoy::platform::is_desktop()) {
    patch_session.set_save_path_prompt(ui::ask_save_path);
  }
}

namespace app {

void announce_version_change(AppContext &ctx) {
  auto &preferences = ctx.services.preference_manager;
  const std::string current = megatoy::kVersionTag;
  const std::string stored = preferences.last_seen_version();
  const auto action = megatoy::decide_changelog_action(stored, current);
  if (action == megatoy::ChangelogAction::Nothing) {
    return;
  }

  preferences.set_last_seen_version(current);
  if (action != megatoy::ChangelogAction::Show) {
    return;
  }

  // Nothing stored means either a fresh install or a build that predates the
  // change log; neither can claim to have updated anything.
  const std::string message = stored.empty()
                                  ? "Welcome to megatoy " + current + "."
                                  : "Updated to megatoy " + current + ".";
  megatoy::status::info(
      message, megatoy::status::lasts::kLong,
      {"What's New", [&ctx] { ctx.state.open_change_log = true; }});
}

void apply_audio_preferences(AudioManager &audio,
                             const PreferenceManager::UIPreferences &prefs,
                             const PreferenceManager::UIPreferences *previous) {
  const auto differs = [&](auto member) {
    return previous == nullptr || prefs.*member != previous->*member;
  };
  using Prefs = PreferenceManager::UIPreferences;
  if (differs(&Prefs::ym2612_core)) {
    audio.set_core_type(
        static_cast<ym2612::CoreType>(std::clamp(prefs.ym2612_core, 0, 1)));
  }
  if (differs(&Prefs::ym2612_chip_type)) {
    audio.set_chip_type(static_cast<ym2612::ChipType>(
        std::clamp(prefs.ym2612_chip_type, 0, 1)));
  }
  if (differs(&Prefs::use_velocity) ||
      differs(&Prefs::velocity_sensitivity_depth) ||
      differs(&Prefs::steal_oldest_note_when_full)) {
    audio.set_note_options(prefs.use_velocity, prefs.velocity_sensitivity_depth,
                           prefs.steal_oldest_note_when_full);
  }
  if (differs(&Prefs::use_pitch_bend) || differs(&Prefs::use_mod_wheel)) {
    audio.set_performance_options(prefs.use_pitch_bend, prefs.use_mod_wheel);
  }
}

} // namespace app

void AppServices::initialize_app(AppState &state) {
  path_service.ensure_directories();
#if defined(MEGATOY_PLATFORM_DESKTOP)
  patches::background_folder_scan::configure(persistent_parse_cache.get());
#endif
  patch_session.initialize_patch_defaults();
  std::optional<ym2612::Patch> url_patch;
#if defined(MEGATOY_PLATFORM_WEB)
  // Read against the defaults, before anything else is opened.
  if (auto patch = platform::web::patch_url::load_patch_from_current_url(
          patch_session.current_patch())) {
    url_patch = std::move(*patch);
  }
#endif
  if (!patch_session.restore_open_documents() && !url_patch) {
    patch_session.restore_patch(preference_manager.last_patch_path());
  }
  if (url_patch) {
    // The URL follows the active patch, so a reload finds the document it
    // came from already open.
    if (const auto open = patch_session.find_document_with_sound(*url_patch)) {
      patch_session.activate(*open);
    } else {
      patch_session.open_or_activate_patch(*url_patch, {}, /*pinned=*/false);
    }
  }
  state.reveal_document = patch_session.active_document_id();

  if (!audio_manager.initialize(
          SampleRate,
          preference_manager.ui_preferences().audio_buffer_frames)) {
    megatoy::status::error(
        "Audio device unavailable -- megatoy is running without sound.",
        megatoy::status::lasts::kUntilClosed);
  } else {
    patch_session.apply_patch_to_audio();
  }

  state.prefs = preference_manager.ui_preferences();
  app::apply_audio_preferences(audio_manager, state.prefs);

  const auto &prefs = state.prefs;
  auto &input = state.input_state;
  const auto clamp_scale = [](int value) {
    value = std::clamp(value, 0, kScaleCount - 1);
    return static_cast<Scale>(value);
  };
  const auto clamp_key = [](int value) {
    value = std::clamp(value, 0, static_cast<int>(Key::B));
    return static_cast<Key>(value);
  };
  input.midi_keyboard_settings.scale = clamp_scale(prefs.midi_keyboard_scale);
  input.midi_keyboard_settings.key = clamp_key(prefs.midi_keyboard_key);
  input.keyboard_typing_octave =
      static_cast<uint8_t>(std::clamp(prefs.midi_keyboard_typing_octave, 0, 7));
  input.keyboard_typing_upper_octave = static_cast<uint8_t>(
      std::clamp(prefs.midi_keyboard_typing_upper_octave, 0, 7));
}

history::HistoryManager &AppServices::history() {
  return histories[patch_session.active_document_id()];
}

void AppServices::prune_histories() {
  std::erase_if(histories, [this](const auto &entry) {
    return patch_session.find_document(entry.first) == nullptr;
  });
}

void AppServices::shutdown_app() {
  audio_manager.submit(audio::AudioCommand::all_notes_off());
#if defined(MEGATOY_PLATFORM_DESKTOP)
  // Join first: a scan still running writes into the same cache.
  patches::background_folder_scan::shutdown();
  if (persistent_parse_cache && persistent_parse_cache->dirty()) {
    persistent_parse_cache->save();
  }
#endif
  audio_manager.shutdown();
}
