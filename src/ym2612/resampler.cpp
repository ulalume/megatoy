#include "ym2612/resampler.hpp"

#include <algorithm>

namespace ym2612 {

namespace {

// Input positions are fixed point with this many fraction bits.
constexpr uint32_t kFractionBits = 11;
constexpr uint32_t kOne = 1u << kFractionBits;

uint32_t whole(uint32_t position) { return position >> kFractionBits; }
uint32_t whole_up(uint32_t position) { return whole(position + kOne - 1); }

int32_t average(const std::vector<int32_t> &in, uint32_t from, uint32_t to) {
  int64_t sum = 0;
  for (uint32_t at = from; at < to;) {
    const uint32_t end = std::min((whole(at) + 1) * kOne, to);
    sum += static_cast<int64_t>(in[whole(at)]) * (end - at);
    at = end;
  }
  return static_cast<int32_t>(sum * Resampler::kGain / (to - from));
}

int32_t interpolate(int32_t from, int32_t to, int64_t fraction) {
  return static_cast<int32_t>((from * (kOne - fraction) + to * fraction) *
                              Resampler::kGain / kOne);
}

} // namespace

Resampler::Resampler(Chip &chip, uint32_t output_rate)
    : chip_(&chip), input_rate_(chip.native_sample_rate()),
      output_rate_(output_rate),
      // One frame carried over, and the input kMaxFrames can span.
      left_(whole_up(input_position(kMaxFrames)) + 2), right_(left_.size()),
      out_(kMaxFrames) {
  if (input_rate_ < output_rate_) {
    chip_->render(&next_.left, &next_.right, 1);
  }
}

uint32_t Resampler::input_position(uint64_t output_frame) const {
  return static_cast<uint32_t>(output_frame * kOne * input_rate_ /
                               output_rate_);
}

std::span<Resampler::Frame> Resampler::render(uint32_t frames) {
  const std::span out(out_.data(), frames);
  if (input_rate_ < output_rate_) {
    interpolate_up(out);
  } else {
    average_down(out);
  }
  if (output_frame_ >= output_rate_) {
    output_frame_ -= output_rate_;
    input_frame_ -= input_rate_;
  }
  return out;
}

void Resampler::average_down(std::span<Frame> out) {
  const uint32_t start = input_position(output_frame_);
  output_frame_ += static_cast<uint32_t>(out.size());
  const uint32_t input_end = whole_up(input_position(output_frame_));
  left_[0] = last_.left;
  right_[0] = last_.right;
  chip_->render(&left_[1], &right_[1], input_end - input_frame_);

  const uint32_t base = kOne + start - input_frame_ * kOne;
  uint32_t to = base;
  for (uint32_t i = 0; i < out.size(); ++i) {
    const uint32_t from = to;
    to = base + input_position(i + 1);
    out[i] = {average(left_, from, to), average(right_, from, to)};
  }
  last_ = {left_[whole(to)], right_[whole(to)]};
  input_frame_ = input_end;
}

void Resampler::interpolate_up(std::span<Frame> out) {
  for (Frame &frame : out) {
    const uint32_t position = input_position(output_frame_++);
    if (whole_up(position) != input_frame_) {
      last_ = next_;
      chip_->render(&next_.left, &next_.right, 1);
      ++input_frame_;
    }
    // Counted up to kOne, not from 0: a whole position is next_ itself.
    const uint32_t fraction = (position + kOne - 1) % kOne + 1;
    frame = {interpolate(last_.left, next_.left, fraction),
             interpolate(last_.right, next_.right, fraction)};
  }
}

} // namespace ym2612
