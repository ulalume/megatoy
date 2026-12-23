#pragma once

#include "audio/audio_transport.hpp"
#include "support/patches.hpp"
#include "support/test.hpp"

#include <cstdint>
#include <utility>
#include <vector>

/// Opens and takes commands; renders only what a test asks for.
class SilentTransport final : public AudioTransport {
public:
  bool start(std::uint32_t, RenderCallback callback) override {
    if (starts_to_refuse_ > 0) {
      --starts_to_refuse_;
      return false;
    }
    callback_ = std::move(callback);
    ++start_count_;
    return true;
  }
  void stop() override { callback_ = {}; }
  bool is_active() const override { return static_cast<bool>(callback_); }
  void set_buffer_frames(int frames) override { buffer_frames_ = frames; }

  int default_buffer_frames() const override { return default_frames; }

  /// What the device uses when it is asked for no size; 0 for none.
  int default_frames = 0;
  int buffer_frames() const { return buffer_frames_; }
  int start_count() const { return start_count_; }

  /// Refuse the next `count` calls to start(), as a device that will not open
  /// at the requested size does.
  void refuse_next_starts(int count) { starts_to_refuse_ = count; }

  float render_ac_peak(std::uint32_t frames) {
    CHECK(callback_);
    std::vector<std::int16_t> pcm(static_cast<std::size_t>(frames) * 2, 0);
    const auto bytes =
        static_cast<std::uint32_t>(pcm.size() * sizeof(std::int16_t));
    CHECK(callback_(bytes, pcm.data()) == bytes);
    return ac_peak(pcm);
  }

private:
  RenderCallback callback_;
  int buffer_frames_ = 0;
  int start_count_ = 0;
  int starts_to_refuse_ = 0;
};
