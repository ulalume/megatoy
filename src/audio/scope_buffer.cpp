#include "audio/scope_buffer.hpp"

#include <algorithm>
#include <cmath>

namespace audio {

namespace {
constexpr std::size_t kMask = ScopeBuffer::kCapacity - 1;
// Above the residual one-LSB noise floor after the DC blocker, but low enough
// to keep quiet release tails animated.
constexpr float kVisibleSignalThreshold = 0.0001f;
static_assert((ScopeBuffer::kCapacity & kMask) == 0,
              "ScopeBuffer::kCapacity must be a power of two");
} // namespace

void ScopeBuffer::clear() {
  std::fill(left_.begin(), left_.end(), 0.0f);
  std::fill(right_.begin(), right_.end(), 0.0f);
  write_position_.store(0, std::memory_order_relaxed);
  clip_end_.store(0, std::memory_order_relaxed);
  signal_end_.store(0, std::memory_order_relaxed);
}

void ScopeBuffer::write(const float *interleaved, std::size_t frames) {
  if (interleaved == nullptr || frames == 0) {
    return;
  }

  std::uint64_t position = write_position_.load(std::memory_order_relaxed);
  for (std::size_t i = 0; i < frames; ++i) {
    const float l = interleaved[i * 2 + 0];
    const float r = interleaved[i * 2 + 1];

    const float peak = std::max(std::fabs(l), std::fabs(r));
    if (peak >= 1.0f) {
      clip_end_.store(position + i + 1, std::memory_order_relaxed);
    }
    if (peak >= kVisibleSignalThreshold) {
      signal_end_.store(position + i + 1, std::memory_order_relaxed);
    }

    const std::size_t index = static_cast<std::size_t>(position + i) & kMask;
    left_[index] = std::clamp(l, -1.0f, 1.0f);
    right_[index] = std::clamp(r, -1.0f, 1.0f);
  }

  write_position_.store(position + frames, std::memory_order_release);
}

void ScopeBuffer::snapshot(std::size_t frames, std::vector<float> &left,
                           std::vector<float> &right) const {
  const std::uint64_t end = write_position_.load(std::memory_order_acquire);
  const std::size_t available =
      static_cast<std::size_t>(std::min<std::uint64_t>(end, kCapacity));
  const std::size_t count = std::min(frames, available);

  left.resize(count);
  right.resize(count);
  if (count == 0) {
    return;
  }

  const std::uint64_t start = end - count;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t index = static_cast<std::size_t>(start + i) & kMask;
    left[i] = left_[index];
    right[i] = right_[index];
  }
}

std::uint64_t ScopeBuffer::frames_written() const {
  return write_position_.load(std::memory_order_acquire);
}

bool ScopeBuffer::ended_within(const std::atomic<std::uint64_t> &end,
                               std::uint64_t window) const {
  const std::uint64_t now = write_position_.load(std::memory_order_acquire);
  const std::uint64_t last = end.load(std::memory_order_relaxed);
  return last != 0 && last + window >= now;
}

} // namespace audio
