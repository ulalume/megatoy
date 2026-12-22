#include "audio/audio_engine.hpp"
#include "support/files.hpp"
#include "support/test.hpp"
#include "ym2612/note.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <sstream>
#include <string>
#include <vector>

namespace {

using audio::AudioCommand;
using ym2612::ChipType;
using ym2612::CoreType;

const std::filesystem::path reference_file =
    MEGATOY_TESTS_DIR "/audio/sound_reference.txt";

/// The reference keeps the last frame of every kThinning, kKeptFrames of them
/// for each step.
constexpr std::uint32_t kThinning = 367;
constexpr std::uint32_t kKeptFrames = 4;
constexpr std::uint32_t kStepFrames = kThinning * kKeptFrames;

/// Commands given at once, before kStepFrames are rendered.
using Step = std::vector<AudioCommand>;

AudioCommand play(int midi_note, int velocity) {
  return AudioCommand::note_on(
      ym2612::Note::from_midi_note(static_cast<std::uint8_t>(midi_note)),
      static_cast<std::uint8_t>(velocity));
}

AudioCommand release(int midi_note) {
  return AudioCommand::note_off(
      ym2612::Note::from_midi_note(static_cast<std::uint8_t>(midi_note)));
}

/// Between the eight algorithms every field of a patch takes several values.
AudioCommand patch_with(std::uint8_t algorithm) {
  const std::uint8_t a = algorithm;
  ym2612::GlobalSettings global;
  global.lfo_enable = a % 4 != 2;
  global.lfo_frequency = 4 + a % 4;
  ym2612::ChannelSettings channel;
  channel.left_speaker = a != 3;
  channel.right_speaker = a != 5;
  channel.amplitude_modulation_sensitivity = (a + 1) % 4;
  channel.frequency_modulation_sensitivity = 7 - a;
  ym2612::ChannelInstrument instrument;
  instrument.algorithm = a;
  instrument.feedback = (a + 5) % 8;
  for (std::uint8_t op = 0; op < 4; ++op) {
    auto &settings = instrument.operators[op];
    settings.attack_rate = 31 - (a + op) % 4 * 4;
    settings.decay_rate = 12 + (a * 3 + op) % 12;
    settings.sustain_rate = 5 + (a + op * 5) % 16;
    settings.release_rate = 7 + (a + op) % 8;
    settings.sustain_level = 1 + (a + op) % 5;
    settings.total_level = 14 + (a * 5 + op * 7) % 24;
    settings.key_scale = (a + op) % 4;
    settings.multiple = (a + op * 3) % 16;
    settings.detune = (a + op) % 8;
    settings.ssg_enable = (a + op) % 3 == 0;
    settings.ssg_type_envelope_control = a;
    if (settings.ssg_enable) {
      settings.attack_rate = 31;
    }
    settings.amplitude_modulation_enable = (a + op) % 2 == 0;
  }
  return AudioCommand::apply_patch(global, channel, instrument);
}

/// For each algorithm: a chord, one of its notes let go and played again, four
/// notes more than leave a free channel, and all of them let go.
std::vector<Step> script() {
  std::vector<Step> steps;
  for (std::uint8_t a = 0; a < 8; ++a) {
    const int root = 40 + a * 3;
    steps.push_back({patch_with(a), AudioCommand::mod_wheel(a == 2 ? 110 : 0),
                     play(root, 127), play(root + 7, 90), play(root + 16, 60)});
    steps.push_back({release(root + 7), play(root + 7, 110)});
    steps.push_back({play(root + 24, 100), play(root + 28, 80),
                     play(root + 31, 120), play(root + 36, 70)});
    steps.push_back({AudioCommand::all_notes_off()});
  }
  return steps;
}

/// The script's sound, interleaved, rendered `block` frames at a time and up
/// to the next step.
std::vector<std::int16_t> render(CoreType core, ChipType chip,
                                 std::uint32_t block) {
  AudioEngine engine;
  engine.set_performance_options(false, true);
  CHECK(engine.initialize(44100));
  CHECK(engine.submit(AudioCommand::set_core_type(core)));
  CHECK(engine.submit(AudioCommand::set_chip_type(chip)));
  std::vector<std::int16_t> sound;
  for (const Step &step : script()) {
    for (const auto &command : step) {
      CHECK(engine.submit(command));
    }
    for (std::uint32_t done = 0; done < kStepFrames;) {
      const auto frames = std::min(block, kStepFrames - done);
      sound.resize(sound.size() + frames * 2);
      const auto bytes = frames * engine.frame_size();
      CHECK(engine.render(bytes, sound.data() + sound.size() - frames * 2) ==
            bytes);
      done += frames;
    }
  }
  return sound;
}

/// A line for each step of the script, on each core as each chip.
std::string thinned_sound() {
  std::ostringstream text;
  for (const auto core : {CoreType::Nuked, CoreType::Ymfm}) {
    for (const auto chip : {ChipType::Ym2612, ChipType::Ym3438}) {
      const auto sound = render(core, chip, kStepFrames);
      for (std::size_t frame = kThinning; frame * 2 <= sound.size();
           frame += kThinning) {
        text << sound[frame * 2 - 2] << ' ' << sound[frame * 2 - 1]
             << (frame % kStepFrames == 0 ? '\n' : ' ');
      }
    }
  }
  return text.str();
}

/// The filter that removes DC is in floating point, whose last bit differs
/// between compilers, and the resampler rounds its place at each block.
constexpr int kTolerance = 2;

TEST_CASE("the sound is that of the reference") {
  std::istringstream expected(read_text(reference_file));
  std::istringstream heard(thinned_sound());
  int count = 0;
  for (int value = 0, wanted = 0; heard >> value; ++count) {
    const auto line = count / (kKeptFrames * 2) + 1;
    DOCTEST_CAPTURE(line);
    CHECK((expected >> wanted));
    CHECK(std::abs(value - wanted) <= kTolerance);
  }
  CHECK(count > 0);
  int left = 0;
  CHECK(!(expected >> left));
}

// Run by name with --no-skip, after a change that is meant to be heard.
TEST_CASE("write a new sound reference" * doctest::skip()) {
  write_text(reference_file, thinned_sound());
}

TEST_CASE("the size of the blocks is not heard") {
  for (const auto core : {CoreType::Nuked, CoreType::Ymfm}) {
    const auto whole = render(core, ChipType::Ym2612, kStepFrames);
    for (const std::uint32_t block : {1u, 64u, 441u, 1000u}) {
      const auto in_blocks = render(core, ChipType::Ym2612, block);
      int difference = 0;
      for (std::size_t i = 0; i < whole.size(); ++i) {
        difference = std::max(difference, std::abs(in_blocks[i] - whole[i]));
      }
      DOCTEST_CAPTURE(block);
      CHECK(difference <= kTolerance);
    }
  }
}

} // namespace
