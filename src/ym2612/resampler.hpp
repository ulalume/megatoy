#pragma once

#include "ym2612/chip.hpp"
#include <cstdint>
#include <span>
#include <vector>

namespace ym2612 {

/**
 * Brings a chip from its native rate to the output's: the average over each
 * output frame's span on the way down, linear interpolation on the way up.
 *
 * Derived from libvgm's emu/Resampler; see licenses/THIRD_PARTY_NOTICES.md.
 */
class Resampler {
public:
  struct Frame {
    int32_t left = 0;
    int32_t right = 0;
  };

  /// A full-scale chip sample comes out as Chip::kFullScale * kGain.
  static constexpr int32_t kGain = 256;
  static constexpr uint32_t kMaxFrames = 4096;

  Resampler(Chip &chip, uint32_t output_rate);

  /// Takes over with a chip of the same native rate.
  void set_chip(Chip &chip) { chip_ = &chip; }

  /// The next `frames` output frames, at most kMaxFrames, kept until the next
  /// call. Positions are rounded once a call, so the size of the calls can
  /// change a sample by one step.
  std::span<Frame> render(uint32_t frames);

private:
  void average_down(std::span<Frame> out);
  void interpolate_up(std::span<Frame> out);
  uint32_t input_position(uint64_t output_frame) const;

  Chip *chip_;
  uint32_t input_rate_;
  uint32_t output_rate_;
  /// Both count from the same instant, and go back a second together.
  uint32_t output_frame_ = 0;
  uint32_t input_frame_ = 0;
  Frame last_;
  Frame next_;
  std::vector<int32_t> left_;
  std::vector<int32_t> right_;
  std::vector<Frame> out_;
};

} // namespace ym2612
