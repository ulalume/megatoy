#include "channel.hpp"
#include "device.hpp"

namespace ym2612 {

void Channel::write_settings(const ChannelSettings &settings) {
  const auto &[value, port] = channel_index_to_value(index);
  device.write(0xB4 + value,
               settings.left_speaker << 7 | settings.right_speaker << 6 |
                   settings.amplitude_modulation_sensitivity << 4 |
                   settings.frequency_modulation_sensitivity,
               port);
}

void Channel::write_instrument(const ChannelInstrument &instrument) {
  const auto &[value, port] = channel_index_to_value(index);
  device.write(0xB0 + value, instrument.feedback << 3 | instrument.algorithm,
               port);

  for (const OperatorIndex op : all_operator_indices) {
    write_operator(op, instrument.operators[static_cast<uint8_t>(op)]);
  }
}

void Channel::write_operator(OperatorIndex op,
                             const OperatorSettings &settings) {
  const auto &[value, port] = channel_index_to_value(index);
  const auto c_o = value + (static_cast<uint16_t>(op) << 2);
  device.write(0x30 + c_o, settings.detune << 4 | settings.multiple, port);
  device.write(0x40 + c_o, settings.total_level, port);
  device.write(0x50 + c_o, settings.key_scale << 6 | settings.attack_rate,
               port);
  device.write(0x60 + c_o,
               settings.amplitude_modulation_enable << 7 | settings.decay_rate,
               port);
  device.write(0x70 + c_o, settings.sustain_rate, port);
  device.write(0x80 + c_o, settings.sustain_level << 4 | settings.release_rate,
               port);
  device.write(0x90 + c_o,
               settings.ssg_enable << 3 | settings.ssg_type_envelope_control,
               port);
}

void Channel::write_frequency(const Note &note, float bend_semitones) {
  const auto frequency = frequency_with_bend(note, bend_semitones);
  const auto &[value, port] = channel_index_to_value(index);
  device.write(0xA4 + value,
               (frequency.block << 3) | ((frequency.fnum >> 8) & 0x07), port);
  device.write(0xA0 + value, frequency.fnum & 0xFF, port);
}

void Channel::write_key_on(bool op1, bool op2, bool op3, bool op4) {
  write_keys(int{op1} | op2 << 1 | op3 << 2 | op4 << 3);
}

void Channel::write_key_off() { write_keys(0); }

void Channel::write_keys(int operators) {
  // The key register has the channels as 0-2 and 4-6.
  const int number = static_cast<int>(index);
  device.write(0x28, static_cast<uint8_t>(operators << 4 |
                                          (number + (number >= 3 ? 1 : 0))));
}

} // namespace ym2612
