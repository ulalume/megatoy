#pragma once

#include "ym2612/chip.hpp"
#include "ym2612/note.hpp"
#include "ym2612/types.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace audio {

/**
 * Something to do to the chip, handed to the audio thread. Every chip write
 * goes through here, so that only one thread touches the chip. A note is
 * played with the instrument the engine last received.
 */
struct AudioCommand {
  enum class Type : uint8_t {
    NoteOn,
    NoteOff,
    AllNotesOff,
    ApplyPatch,
    PitchBend,
    ModWheel,
    SetChipType,
    SetCore,
    ReleaseSource,
    Sustain,
  };

  Type type = Type::AllNotesOff;
  ym2612::Note note{};
  uint8_t velocity = 0;
  // Who plays: the app's own keyboards, or one MIDI input. Notes, the
  // sustain pedal and ReleaseSource carry it.
  uint8_t source = 0;
  // Sustain only.
  bool pedal_down = false;
  // Performance commands only. Pitch bend is raw MIDI 14-bit (8192 center),
  // while mod wheel is the MIDI CC1 value (0..127).
  uint16_t pitch_bend_value = 8192;
  uint8_t mod_wheel_value = 0;
  ym2612::ChipType chip_type = ym2612::ChipType::Ym2612;
  ym2612::CoreType core_type = ym2612::CoreType::Nuked;

  // ApplyPatch only, without the name: the command has to stay trivially
  // copyable, so that the queue never allocates and the web can post its bytes.
  ym2612::GlobalSettings global{};
  ym2612::ChannelSettings channel{};
  ym2612::ChannelInstrument instrument{};

  static AudioCommand note_on(ym2612::Note note, uint8_t velocity,
                              uint8_t source = 0) {
    return {.type = Type::NoteOn,
            .note = note,
            .velocity = velocity,
            .source = source};
  }

  static AudioCommand note_off(ym2612::Note note, uint8_t source = 0) {
    return {.type = Type::NoteOff, .note = note, .source = source};
  }

  /// Everything `source` holds comes up, its pedal with it: it is gone.
  static AudioCommand release_source(uint8_t source) {
    return {.type = Type::ReleaseSource, .source = source};
  }

  static AudioCommand sustain(uint8_t source, bool pedal_down) {
    return {.type = Type::Sustain, .source = source, .pedal_down = pedal_down};
  }

  static AudioCommand all_notes_off() { return {.type = Type::AllNotesOff}; }

  static AudioCommand apply_patch(const ym2612::GlobalSettings &global,
                                  const ym2612::ChannelSettings &channel,
                                  const ym2612::ChannelInstrument &instrument) {
    return {.type = Type::ApplyPatch,
            .global = global,
            .channel = channel,
            .instrument = instrument};
  }

  static AudioCommand pitch_bend(uint16_t value) {
    return {.type = Type::PitchBend, .pitch_bend_value = value};
  }

  static AudioCommand mod_wheel(uint8_t value) {
    return {.type = Type::ModWheel, .mod_wheel_value = value};
  }

  static AudioCommand set_chip_type(ym2612::ChipType type) {
    return {.type = Type::SetChipType, .chip_type = type};
  }

  static AudioCommand set_core_type(ym2612::CoreType type) {
    return {.type = Type::SetCore, .core_type = type};
  }
};

/**
 * Single-producer, single-consumer ring buffer. push() never blocks and never
 * allocates, so a MIDI driver callback can call it; when full, it drops the
 * command and reports false.
 */
class AudioCommandQueue {
public:
  explicit AudioCommandQueue(std::size_t capacity = 256)
      : buffer_(capacity), capacity_(capacity), write_(0), read_(0) {}

  bool push(const AudioCommand &command) {
    const std::size_t write = write_.load(std::memory_order_relaxed);
    const std::size_t next = (write + 1) % capacity_;
    if (next == read_.load(std::memory_order_acquire)) {
      return false; // full
    }
    buffer_[write] = command;
    write_.store(next, std::memory_order_release);
    return true;
  }

  bool pop(AudioCommand &out) {
    const std::size_t read = read_.load(std::memory_order_relaxed);
    if (read == write_.load(std::memory_order_acquire)) {
      return false; // empty
    }
    out = buffer_[read];
    read_.store((read + 1) % capacity_, std::memory_order_release);
    return true;
  }

private:
  std::vector<AudioCommand> buffer_;
  std::size_t capacity_;
  std::atomic<std::size_t> write_;
  std::atomic<std::size_t> read_;
};

} // namespace audio
