#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace audio {

/**
 * Ring buffer of recent stereo output, written by the audio thread and read
 * by the UI.
 *
 * Single producer, single consumer. Reads are not synchronized against
 * concurrent writes: a snapshot taken while the producer wraps around can mix
 * samples from two passes. That is acceptable for a scope display -- the cost
 * of a lock on the audio thread is not -- and the buffer is large enough that
 * it takes an unusually stalled UI frame to happen at all.
 */
class ScopeBuffer {
public:
  /// Must be a power of two.
  static constexpr std::size_t kCapacity = 8192;

  void clear();

  /// Audio thread: append `frames` interleaved stereo samples in [-1, 1].
  void write(const float *interleaved, std::size_t frames);

  /**
   * UI thread: copy the newest `frames` samples (oldest first) into `left`
   * and `right`, resizing them to the number of frames actually available.
   */
  void snapshot(std::size_t frames, std::vector<float> &left,
                std::vector<float> &right) const;

  /// Total frames written since construction or the last clear().
  std::uint64_t frames_written() const;

  /// True if a sample reached full scale within the last `window` frames.
  bool clipped_within(std::uint64_t window) const {
    return ended_within(clip_end_, window);
  }

  /// True while recent output is strong enough to visibly move the waveform.
  bool signal_within(std::uint64_t window) const {
    return ended_within(signal_end_, window);
  }

private:
  bool ended_within(const std::atomic<std::uint64_t> &end,
                    std::uint64_t window) const;

  // On the heap: AppServices, which holds them, may be on a browser's stack.
  // Never resized, as the audio thread writes to them.
  std::vector<float> left_ = std::vector<float>(kCapacity);
  std::vector<float> right_ = std::vector<float>(kCapacity);

  std::atomic<std::uint64_t> write_position_{0};
  /// The position after the last frame that clipped, or that shows; 0 for
  /// none.
  std::atomic<std::uint64_t> clip_end_{0};
  std::atomic<std::uint64_t> signal_end_{0};
};

} // namespace audio
