#pragma once
#include "note.hpp"
#include "ym2612/types.hpp"

namespace ym2612 {

class Device;

class Channel {
public:
  Channel(Device &device, ChannelIndex index) : device(device), index(index) {}

  void write_settings(const ChannelSettings &settings);
  void write_instrument(const ChannelInstrument &instrument);
  void write_frequency(const Note &note, float bend_semitones = 0.0f);
  void write_key_on(bool op1, bool op2, bool op3, bool op4);
  void write_key_off();

private:
  void write_operator(OperatorIndex op, const OperatorSettings &settings);
  void write_keys(int operators);

  Device &device;
  ChannelIndex index;
};

} // namespace ym2612
