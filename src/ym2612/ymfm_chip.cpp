#include "ym2612/ymfm_chip.hpp"

#include <array>
#include <ymfm_opn.h>

namespace ym2612 {

namespace {

template <typename Chip> class Core {
public:
  Core() { reset(); }

  uint32_t sample_rate(uint32_t clock) const {
    return chip_.sample_rate(clock);
  }

  void reset() {
    chip_.reset();
    keys_ = {};
    address_ = 0;
  }

  void write(uint8_t offset, uint8_t data) {
    // Register 0x28 is key-on/off. The envelope generator only reacts to a
    // change sampled while the chip is clocked. Retriggers require the falling
    // edge to be clocked before the following rising edge.
    if (offset == 0) {
      address_ = data;
    } else if (offset == 1 && address_ == 0x28) {
      const uint8_t slot = data & 0x07;
      const uint8_t held = keys_[slot];
      keys_[slot] = data & 0xF0;
      if (const uint8_t rising = keys_[slot] & ~held; rising != 0) {
        chip_.write(0, 0x28);
        chip_.write(1, static_cast<uint8_t>((held & ~rising) | slot));
        typename Chip::output_data discard;
        chip_.generate(&discard, 1);
      }
    }
    chip_.write(offset, data);
  }

  void render(int32_t *left, int32_t *right, uint32_t frames) {
    typename Chip::output_data sample;
    for (uint32_t i = 0; i < frames; ++i) {
      chip_.generate(&sample, 1);
      left[i] = sample.data[0];
      right[i] = sample.data[1];
    }
  }

private:
  /// The default: a YM2612 asks nothing of its host.
  ymfm::ymfm_interface interface_;
  Chip chip_{interface_};
  /// The operators keyed on, by the channel's number in register 0x28.
  std::array<uint8_t, 8> keys_{};
  uint8_t address_ = 0;
};

} // namespace

struct YmfmChip::Impl {
  uint32_t clock;
  ChipType chip_type = ChipType::Ym2612;
  Core<ymfm::ym2612> ym2612{};
  Core<ymfm::ym3438> ym3438{};

  template <typename Call> void with_core(Call call) {
    if (chip_type == ChipType::Ym2612) {
      call(ym2612);
    } else {
      call(ym3438);
    }
  }
};

YmfmChip::YmfmChip(uint32_t clock) : impl_(new Impl{clock}) {}

YmfmChip::~YmfmChip() = default;

uint32_t YmfmChip::native_sample_rate() const {
  // The YM3438's divider is the same.
  return impl_->ym2612.sample_rate(impl_->clock);
}

void YmfmChip::set_chip_type(ChipType type) { impl_->chip_type = type; }

void YmfmChip::reset() {
  impl_->with_core([](auto &core) { core.reset(); });
}

void YmfmChip::write(uint8_t offset, uint8_t data) {
  impl_->with_core([&](auto &core) { core.write(offset, data); });
}

void YmfmChip::render(int32_t *left, int32_t *right, uint32_t frames) {
  impl_->with_core([&](auto &core) { core.render(left, right, frames); });
}

} // namespace ym2612
