#pragma once

#include "ym2612/note.hpp"
#include "ym2612/types.hpp"
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace ym2612 {
class Device;
} // namespace ym2612

/**
 * One channel's note: which, when its key went down, and when it came up. The
 * record outlives the note-off, since the voice is still releasing; only the
 * channel's next key-on replaces it.
 */
struct VoiceActivity {
  /// Counts key-ons across all channels, never back, so the largest is the
  /// newest voice. Zero means the channel has never sounded.
  uint64_t sequence = 0;
  uint64_t key_on_sample = 0;
  /// Only meaningful while `held` is false.
  uint64_t key_off_sample = 0;
  uint8_t midi_note = 0;
  bool held = false;

  bool valid() const { return sequence != 0; }
};

/**
 * The six voices plus the chip's clock, read in one go so every voice is
 * timed against the same instant. `now_samples` and the key stamps are all
 * output frames rendered since the engine started.
 */
struct VoiceActivityFrame {
  std::array<VoiceActivity, 6> voices{};
  uint64_t now_samples = 0;
  uint32_t sample_rate = 44100;
};

/**
 * Decides which of the chip's six channels a note plays on.
 *
 * A note is held by every source that has its key down -- the app's own
 * keyboards are one, each MIDI input another -- and comes up when the last of
 * them lets go, or stays until the sustain pedal does while one is down.
 *
 * Only the audio thread touches the allocation state; other threads read the
 * published copy of each voice.
 */
class ChannelAllocator {
public:
  struct ChannelClaim {
    ym2612::ChannelIndex channel;
    std::optional<ym2612::Note> replaced_note;
  };

  // --- audio thread only ---

  /// Nothing is claimed for a note a key already holds down: `source` holds
  /// it too. One only the pedal holds is struck again, on its own channel.
  /// `sample_position` is where the key-on reaches the chip, in rendered
  /// output frames.
  std::optional<ChannelClaim> note_on(const ym2612::Note &note,
                                      uint8_t velocity, bool allow_voice_steal,
                                      uint64_t sample_position,
                                      uint8_t source = 0);
  std::optional<ym2612::Note> active_note(ym2612::ChannelIndex channel) const;
  std::optional<uint8_t> active_velocity(ym2612::ChannelIndex channel) const;
  /// True when the note came up: no other source and no pedal holds it.
  bool note_off(const ym2612::Note &note, ym2612::Device &device,
                uint64_t sample_position, uint8_t source = 0);
  /// `source` lets go of every note and of its pedal.
  void release_source(uint8_t source, ym2612::Device &device,
                      uint64_t sample_position);
  /// `source`'s sustain pedal. The notes no key holds come up with the last
  /// pedal.
  void set_sustain(uint8_t source, bool pedal_down, ym2612::Device &device,
                   uint64_t sample_position);
  /// Every note comes up and every pedal counts as up.
  void release_all(ym2612::Device &device, uint64_t sample_position);

  // --- readable from any thread ---

  /// Notes currently sounding, in channel order.
  std::vector<ym2612::Note> published_notes() const;
  /// The same into `out`, without allocating; returns how many there are.
  std::size_t published_notes(std::array<ym2612::Note, 6> &out) const;
  bool published_contains(const ym2612::Note &note) const;

  /// What every channel is playing, or was playing until its key came up.
  std::array<VoiceActivity, 6> published_voices() const;

private:
  struct Channel {
    VoiceActivity voice;
    uint8_t velocity = 0;
    /// A bit for each source with the key down.
    uint32_t holders = 0;
  };

  /// The channel `note` sounds on.
  std::optional<std::size_t> channel_of(const ym2612::Note &note) const;
  void release(std::size_t index, ym2612::Device &device,
               uint64_t sample_position);
  /// The notes neither a key nor a pedal holds come up.
  void release_unheld(ym2612::Device &device, uint64_t sample_position);
  void publish(std::size_t index);
  VoiceActivity published_voice(std::size_t index) const;

  std::array<Channel, 6> channels_{};
  /// A bit for each source with its pedal down.
  uint32_t sustaining_ = 0;
  uint64_t voice_counter_ = 0;

  /**
   * One channel's VoiceActivity as a seqlock: `generation` is odd while a
   * write is in progress. Every field is its own atomic, because a reader may
   * catch a write in flight and plain members would then be a data race.
   */
  struct PublishedVoice {
    std::atomic<uint32_t> generation{0};
    std::atomic<uint64_t> sequence{0};
    std::atomic<uint64_t> key_on{0};
    std::atomic<uint64_t> key_off{0};
    std::atomic<uint8_t> note{0};
    std::atomic<bool> held{false};
  };
  std::array<PublishedVoice, 6> voices_{};
};
