#pragma once

#include "support/test.hpp"

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <miniz.h>
#include <vector>

/// A VGM 1.50 log that keys on an instrument for each of `algorithms`, one
/// channel each.
inline std::vector<std::uint8_t>
make_vgm(std::initializer_list<std::uint8_t> algorithms) {
  std::vector<std::uint8_t> bytes(0x40, 0);
  const auto put_u32 = [&bytes](std::size_t offset, std::uint32_t value) {
    for (int i = 0; i < 4; ++i) {
      bytes[offset + i] = static_cast<std::uint8_t>(value >> (8 * i));
    }
  };
  bytes[0] = 'V';
  bytes[1] = 'g';
  bytes[2] = 'm';
  bytes[3] = ' ';
  put_u32(0x08, 0x150);
  put_u32(0x2c, 7670453); // YM2612 clock
  put_u32(0x34, 0x0c);    // the log starts at 0x40

  const auto write = [&bytes](int address, int data) {
    bytes.insert(bytes.end(), {0x52, static_cast<std::uint8_t>(address),
                               static_cast<std::uint8_t>(data)});
  };
  int channel = 0;
  for (const auto algorithm : algorithms) {
    for (int slot = 0; slot < 4; ++slot) {
      const int base = channel + slot * 4;
      write(0x30 + base, 0x01);
      write(0x40 + base, 0x10);
      write(0x50 + base, 0x1f);
      write(0x60 + base, 0x08);
      write(0x70 + base, 0x04);
      write(0x80 + base, 0x45);
      write(0x90 + base, 0x00);
    }
    write(0xb0 + channel, 0x28 | algorithm);
    write(0x28, 0xf0 | channel);
    ++channel;
  }
  bytes.push_back(0x66); // end of the log
  put_u32(0x04, static_cast<std::uint32_t>(bytes.size() - 4));
  return bytes;
}

inline std::vector<std::uint8_t>
gzip_wrap(const std::vector<std::uint8_t> &plain) {
  std::size_t deflated_size = 0;
  void *deflated = tdefl_compress_mem_to_heap(plain.data(), plain.size(),
                                              &deflated_size, 128);
  CHECK(deflated != nullptr);
  std::vector<std::uint8_t> bytes = {0x1f, 0x8b, 0x08, 0, 0, 0, 0, 0, 0, 0xff};
  const auto *deflated_bytes = static_cast<const std::uint8_t *>(deflated);
  bytes.insert(bytes.end(), deflated_bytes, deflated_bytes + deflated_size);
  mz_free(deflated);
  const auto crc = static_cast<std::uint32_t>(
      mz_crc32(MZ_CRC32_INIT, plain.data(), plain.size()));
  for (const auto value : {crc, static_cast<std::uint32_t>(plain.size())}) {
    for (int shift = 0; shift < 32; shift += 8) {
      bytes.push_back(static_cast<std::uint8_t>(value >> shift));
    }
  }
  return bytes;
}
