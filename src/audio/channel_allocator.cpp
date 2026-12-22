#include "channel_allocator.hpp"
#include "ym2612/channel.hpp"
#include "ym2612/device.hpp"
#include <algorithm>
#include <utility>

namespace {

/// Bounds a reader's retries, so that an audio thread descheduled in the
/// middle of a write cannot hang a UI frame. A channel given up on reads as
/// never having sounded.
constexpr int kSeqlockAttempts = 64;

/// The bit a source holds with. Sources past the last bit share it.
uint32_t holder_bit(uint8_t source) {
  return uint32_t{1} << std::min<uint8_t>(source, 31);
}

} // namespace

// There is one writer: the audio thread, or the caller's while nothing is
// rendering. The fence keeps the fields from becoming visible before the odd
// generation, and the release on the even one from after it.
void ChannelAllocator::publish(std::size_t index) {
  const VoiceActivity &voice = channels_[index].voice;
  PublishedVoice &slot = voices_[index];
  const uint32_t generation = slot.generation.load(std::memory_order_relaxed);
  slot.generation.store(generation + 1, std::memory_order_relaxed);
  std::atomic_thread_fence(std::memory_order_release);
  slot.sequence.store(voice.sequence, std::memory_order_relaxed);
  slot.key_on.store(voice.key_on_sample, std::memory_order_relaxed);
  slot.key_off.store(voice.key_off_sample, std::memory_order_relaxed);
  slot.note.store(voice.midi_note, std::memory_order_relaxed);
  slot.held.store(voice.held, std::memory_order_relaxed);
  slot.generation.store(generation + 2, std::memory_order_release);
}

VoiceActivity ChannelAllocator::published_voice(std::size_t index) const {
  const PublishedVoice &slot = voices_[index];
  for (int attempt = 0; attempt < kSeqlockAttempts; ++attempt) {
    const uint32_t before = slot.generation.load(std::memory_order_acquire);
    if ((before & 1u) != 0u) {
      continue; // a write is in flight
    }
    VoiceActivity voice;
    voice.sequence = slot.sequence.load(std::memory_order_relaxed);
    voice.key_on_sample = slot.key_on.load(std::memory_order_relaxed);
    voice.key_off_sample = slot.key_off.load(std::memory_order_relaxed);
    voice.midi_note = slot.note.load(std::memory_order_relaxed);
    voice.held = slot.held.load(std::memory_order_relaxed);
    // Keeps the reads above from moving past the second one of the
    // generation.
    std::atomic_thread_fence(std::memory_order_acquire);
    if (slot.generation.load(std::memory_order_relaxed) == before) {
      return voice;
    }
  }
  return VoiceActivity{};
}

std::array<VoiceActivity, 6> ChannelAllocator::published_voices() const {
  std::array<VoiceActivity, 6> out{};
  for (std::size_t index = 0; index < voices_.size(); ++index) {
    out[index] = published_voice(index);
  }
  return out;
}

std::vector<ym2612::Note> ChannelAllocator::published_notes() const {
  std::array<ym2612::Note, 6> notes{};
  const std::size_t count = published_notes(notes);
  return {notes.begin(), notes.begin() + static_cast<std::ptrdiff_t>(count)};
}

std::size_t
ChannelAllocator::published_notes(std::array<ym2612::Note, 6> &out) const {
  std::size_t count = 0;
  for (const VoiceActivity &voice : published_voices()) {
    if (voice.held) {
      out[count++] = ym2612::Note::from_midi_note(voice.midi_note);
    }
  }
  return count;
}

bool ChannelAllocator::published_contains(const ym2612::Note &note) const {
  const auto voices = published_voices();
  return std::any_of(voices.begin(), voices.end(),
                     [&](const VoiceActivity &voice) {
                       return voice.held && voice.midi_note == note.midi_note();
                     });
}

std::optional<std::size_t>
ChannelAllocator::channel_of(const ym2612::Note &note) const {
  for (std::size_t index = 0; index < channels_.size(); ++index) {
    const VoiceActivity &voice = channels_[index].voice;
    if (voice.held && voice.midi_note == note.midi_note()) {
      return index;
    }
  }
  return std::nullopt;
}

std::optional<ChannelAllocator::ChannelClaim>
ChannelAllocator::note_on(const ym2612::Note &note, uint8_t velocity,
                          bool allow_voice_steal, uint64_t sample_position,
                          uint8_t source) {
  auto index = channel_of(note);
  if (index && channels_[*index].holders != 0) {
    channels_[*index].holders |= holder_bit(source);
    return std::nullopt;
  }
  if (!index) {
    // An idle channel before a sounding one, and the one struck longest ago.
    const auto oldest =
        std::min_element(channels_.begin(), channels_.end(),
                         [](const Channel &a, const Channel &b) {
                           return std::pair(a.voice.held, a.voice.sequence) <
                                  std::pair(b.voice.held, b.voice.sequence);
                         });
    if (oldest->voice.held && !allow_voice_steal) {
      return std::nullopt;
    }
    index = static_cast<std::size_t>(oldest - channels_.begin());
  }

  // A steal overwrites the record rather than releasing it: the channel is
  // keyed on again at the same instant, so there is no release to draw.
  const auto channel = ym2612::all_channel_indices[*index];
  const ChannelClaim claim{channel, active_note(channel)};
  channels_[*index] = {.voice = {.sequence = ++voice_counter_,
                                 .key_on_sample = sample_position,
                                 .midi_note = note.midi_note(),
                                 .held = true},
                       .velocity = velocity,
                       .holders = holder_bit(source)};
  publish(*index);
  return claim;
}

std::optional<uint8_t>
ChannelAllocator::active_velocity(ym2612::ChannelIndex channel) const {
  const Channel &state = channels_[static_cast<uint8_t>(channel)];
  return state.voice.held ? std::optional(state.velocity) : std::nullopt;
}

std::optional<ym2612::Note>
ChannelAllocator::active_note(ym2612::ChannelIndex channel) const {
  const VoiceActivity &voice = channels_[static_cast<uint8_t>(channel)].voice;
  return voice.held
             ? std::optional(ym2612::Note::from_midi_note(voice.midi_note))
             : std::nullopt;
}

void ChannelAllocator::release(std::size_t index, ym2612::Device &device,
                               uint64_t sample_position) {
  device.channel(ym2612::all_channel_indices[index]).write_key_off();
  channels_[index].voice.held = false;
  channels_[index].voice.key_off_sample = sample_position;
  publish(index);
}

bool ChannelAllocator::note_off(const ym2612::Note &note,
                                ym2612::Device &device,
                                uint64_t sample_position, uint8_t source) {
  const auto index = channel_of(note);
  if (!index) {
    return false;
  }
  uint32_t &holders = channels_[*index].holders;
  holders &= ~holder_bit(source);
  if (holders != 0 || sustaining_ != 0) {
    return false;
  }
  release(*index, device, sample_position);
  return true;
}

void ChannelAllocator::release_unheld(ym2612::Device &device,
                                      uint64_t sample_position) {
  if (sustaining_ != 0) {
    return;
  }
  // The chip takes one key-off after another, so their order is heard: from the
  // lowest note up.
  std::array<std::size_t, 6> by_pitch{0, 1, 2, 3, 4, 5};
  std::sort(
      by_pitch.begin(), by_pitch.end(), [this](std::size_t a, std::size_t b) {
        return channels_[a].voice.midi_note < channels_[b].voice.midi_note;
      });
  for (const std::size_t index : by_pitch) {
    if (channels_[index].voice.held && channels_[index].holders == 0) {
      release(index, device, sample_position);
    }
  }
}

void ChannelAllocator::release_source(uint8_t source, ym2612::Device &device,
                                      uint64_t sample_position) {
  for (Channel &channel : channels_) {
    channel.holders &= ~holder_bit(source);
  }
  set_sustain(source, false, device, sample_position);
}

void ChannelAllocator::set_sustain(uint8_t source, bool pedal_down,
                                   ym2612::Device &device,
                                   uint64_t sample_position) {
  if (pedal_down) {
    sustaining_ |= holder_bit(source);
    return;
  }
  sustaining_ &= ~holder_bit(source);
  release_unheld(device, sample_position);
}

void ChannelAllocator::release_all(ym2612::Device &device,
                                   uint64_t sample_position) {
  for (Channel &channel : channels_) {
    channel.holders = 0;
  }
  sustaining_ = 0;
  release_unheld(device, sample_position);
}
