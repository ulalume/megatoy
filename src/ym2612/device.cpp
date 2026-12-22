#include "ym2612/device.hpp"
#include "ym2612/channel.hpp"
#include "ym2612/nuked_chip.hpp"
#include "ym2612/resampler.hpp"
#include "ym2612/ymfm_chip.hpp"

#include <algorithm>
#include <cstring>

namespace ym2612 {

namespace {

constexpr float kInverseFullScale =
    1.0f / (static_cast<float>(Chip::kFullScale) * Resampler::kGain);

} // namespace

Device::Device() = default;
Device::~Device() { stop(); }

void Device::init(uint32_t sample_rate) {
  stop();
  if (sample_rate == 0) {
    return;
  }

  sample_rate_ = sample_rate;
  nuked_chip_ = std::make_unique<NukedChip>(kClock);
  ymfm_chip_ = std::make_unique<YmfmChip>(kClock);
  nuked_chip_->set_chip_type(chip_type_);
  ymfm_chip_->set_chip_type(chip_type_);
  chip_ = active_chip();
  resampler_ = std::make_unique<Resampler>(*chip_, sample_rate_);
  lowpass_.init(sample_rate_);
}

void Device::stop() {
  resampler_.reset();
  chip_ = nullptr;
  ymfm_chip_.reset();
  nuked_chip_.reset();
  sample_rate_ = 0;
}

Chip *Device::active_chip() {
  return core_type_ == CoreType::Nuked ? nuked_chip_.get() : ymfm_chip_.get();
}

uint32_t Device::native_sample_rate() const {
  return chip_ ? chip_->native_sample_rate() : 0;
}

void Device::set_chip_type(ChipType type) {
  if (chip_ && chip_->chip_type() != type) {
    // An inactive chip must not retain keyed envelopes that can resume when
    // it is selected again.
    chip_->reset();
  }
  chip_type_ = type;
  // Both cores follow, so whichever is selected next is already on the
  // chip the caller asked for.
  if (nuked_chip_) {
    nuked_chip_->set_chip_type(type);
  }
  if (ymfm_chip_) {
    ymfm_chip_->set_chip_type(type);
  }
}

void Device::set_core_type(CoreType type) {
  if (chip_ && core_type_ != type) {
    // An inactive core must not retain keyed envelopes that can resume when
    // it is selected again, nor bus writes it never got to clock in.
    chip_->reset();
  }
  core_type_ = type;
  if (!chip_) {
    return;
  }
  chip_ = active_chip();
  resampler_->set_chip(*chip_);
}

void Device::write(uint8_t reg, uint8_t data, bool port) {
  if (!chip_) {
    return;
  }
  const uint8_t offset = static_cast<uint8_t>(static_cast<uint8_t>(port) << 1);
  chip_->write(offset, reg);                            // register address
  chip_->write(static_cast<uint8_t>(offset + 1), data); // data payload
}

void Device::write_settings(const GlobalSettings &settings) {
  write(0x2B, static_cast<uint8_t>(settings.dac_enable << 7));
  write(0x22, static_cast<uint8_t>(settings.lfo_enable << 3 |
                                   settings.lfo_frequency));
}

void Device::render(uint32_t frames, float *out) {
  if (out == nullptr || frames == 0) {
    return;
  }
  if (!resampler_) {
    std::memset(out, 0, static_cast<size_t>(frames) * 2 * sizeof(float));
    return;
  }

  while (frames > 0) {
    const uint32_t chunk = std::min(frames, Resampler::kMaxFrames);
    for (auto &frame : resampler_->render(chunk)) {
      lowpass_.apply(frame.left, frame.right);
      *out++ = static_cast<float>(frame.left) * kInverseFullScale;
      *out++ = static_cast<float>(frame.right) * kInverseFullScale;
    }
    frames -= chunk;
  }
}

Channel Device::channel(ChannelIndex idx) { return Channel(*this, idx); }

} // namespace ym2612
