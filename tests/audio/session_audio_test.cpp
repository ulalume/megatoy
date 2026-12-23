#include "audio/load_meter.hpp"
#include "support/session_test_environment.hpp"
#include "ym2612/note.hpp"

namespace {

using session_tests::PlayedEnvironment;

void play_with_velocity(AudioManager &audio) {
  const PreferenceManager::UIPreferences prefs;
  audio.set_note_options(/*use_velocity=*/true,
                         prefs.velocity_sensitivity_depth,
                         /*steal_oldest=*/true);
}

TEST_CASE("session applies direct patch mutation") {
  PlayedEnvironment env;
  auto *test_transport = env.transport;
  auto &audio = env.audio;
  auto &session = env.session;
  CHECK(audio.initialize(44100));

  session.current_patch() = make_tone(20);
  CHECK(env.player.update());
  CHECK(!env.player.update());

  play_with_velocity(env.audio);
  CHECK(env.player.note_on(ym2612::Note::from_midi_note(60)));
  const float before = test_transport->render_ac_peak(4410);

  session.current_patch().instrument.operators[0].total_level = 110;
  CHECK(env.player.update());
  const float after = test_transport->render_ac_peak(4410);
  CHECK(after < before * 0.9f);
  CHECK(!env.player.update());

  session.current_patch().name = "name only";
  CHECK(!env.player.update());
}

TEST_CASE("a note plays the patch as it was just changed") {
  PlayedEnvironment env;
  CHECK(env.audio.initialize(44100));
  env.session.current_patch() = make_tone(20);
  CHECK(env.player.note_on(ym2612::Note::from_midi_note(60)));
  CHECK(!env.player.update());
  CHECK(env.transport->render_ac_peak(4410) > 0.0f);
}

TEST_CASE("performance commands do not dirty session") {
  PlayedEnvironment env;
  auto *test_transport = env.transport;
  auto &audio = env.audio;
  auto &session = env.session;
  CHECK(audio.initialize(44100));

  session.current_patch() = make_tone(20);
  session.active_document().mark_as_clean();
  env.player.update();
  test_transport->render_ac_peak(64);
  CHECK(!session.is_modified());
  CHECK(!env.player.update());
  const auto patch_before = session.current_patch();

  CHECK(audio.submit(audio::AudioCommand::pitch_bend(12288)));
  CHECK(audio.submit(audio::AudioCommand::mod_wheel(127)));
  CHECK(audio.submit(audio::AudioCommand::mod_wheel(0)));
  test_transport->render_ac_peak(64);

  CHECK(session.current_patch() == patch_before);
  CHECK(!session.is_modified());
  CHECK(!env.player.update());
}

// A buffer size change reopens the device while the app runs. The patch has
// to survive it, nothing may be left keyed on, and the load history cannot
// carry entries recorded at the previous size.
TEST_CASE("buffer size change reopens the device") {
  PlayedEnvironment env;
  auto *test_transport = env.transport;
  auto &audio = env.audio;
  auto &session = env.session;
  CHECK(audio.initialize(44100, 512));
  CHECK(audio.buffer_frames() == 512);
  CHECK(test_transport->buffer_frames() == 512);
  CHECK(test_transport->start_count() == 1);

  session.current_patch() = make_tone(20);
  env.player.update();

  play_with_velocity(env.audio);
  const auto c4 = ym2612::Note::from_midi_note(60);
  CHECK(env.player.note_on(c4));
  const float sounding = test_transport->render_ac_peak(4410);
  CHECK(sounding > 0.0f);
  CHECK(audio.note_sounding(c4));
  CHECK(audio.load_meter().history().count > 0);

  // Nothing reopens while the frames the preference resolves to stay put.
  CHECK(audio.set_buffer_frames(512));
  CHECK(test_transport->start_count() == 1);

  CHECK(audio.set_buffer_frames(1024));
  CHECK(test_transport->start_count() == 2);
  CHECK(test_transport->buffer_frames() == 1024);
  CHECK(audio.buffer_frames() == 1024);
  CHECK(audio.is_running());

  // The note the reopen interrupted is released, not left sounding.
  CHECK(!audio.note_sounding(c4));
  CHECK(audio.sounding_notes().empty());
  CHECK(audio.load_meter().history().count == 0);

  // The patch came across, so the same note plays at the same level.
  CHECK(env.player.note_on(c4));
  const float after = test_transport->render_ac_peak(4410);
  CHECK(after > sounding * 0.5f);
  audio.submit(audio::AudioCommand::all_notes_off());

  // A device that will not open at the new size keeps the one that works.
  test_transport->refuse_next_starts(1);
  CHECK(!audio.set_buffer_frames(2048));
  CHECK(audio.is_running());
  CHECK(audio.buffer_frames() == 1024);
  CHECK(test_transport->buffer_frames() == 1024);
  CHECK(env.player.note_on(c4));
  CHECK(test_transport->render_ac_peak(4410) > sounding * 0.5f);
  audio.submit(audio::AudioCommand::all_notes_off());
}

TEST_CASE("note allocation") {
  PlayedEnvironment env;
  play_with_velocity(env.audio);

  ym2612::Note c4 = ym2612::Note::from_midi_note(60);
  ym2612::Note e4 = ym2612::Note::from_midi_note(64);

  CHECK(env.audio.submit(audio::AudioCommand::note_on(c4, 90)));
  CHECK(env.audio.note_sounding(c4));
  CHECK(env.audio.submit(audio::AudioCommand::note_on(e4, 70)));
  CHECK(env.audio.note_sounding(e4));

  CHECK(env.audio.submit(audio::AudioCommand::note_off(c4)));
  CHECK(!env.audio.note_sounding(c4));
  env.audio.submit(audio::AudioCommand::all_notes_off());
  CHECK(env.audio.sounding_notes().empty());
}

} // namespace

