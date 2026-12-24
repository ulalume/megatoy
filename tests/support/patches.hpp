#pragma once

#include "patches/patch_write.hpp"
#include "support/files.hpp"
#include "support/test.hpp"
#include "ym2612/patch.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

/// A patch that differs from others made here in its algorithm.
inline ym2612::Patch make_patch(int algorithm) {
  ym2612::Patch patch;
  patch.instrument.algorithm = static_cast<std::uint8_t>(algorithm);
  return patch;
}

/// Writes make_patch(algorithm) to `path`, with the folders above it.
inline void add_patch(const std::filesystem::path &path, int algorithm = 0) {
  std::filesystem::create_directories(path.parent_path());
  CHECK(formats::write_patch(make_patch(algorithm), path));
}

/// Writes a bank with an instrument for each of `algorithms`, called
/// "v<algorithm>" or nothing.
inline void add_bank(const std::filesystem::path &path,
                     std::initializer_list<int> algorithms, bool named = true) {
  std::string text = "//MiOPMdrv\n";
  int index = 0;
  for (const int algorithm : algorithms) {
    const auto number = std::to_string(algorithm);
    text += "@:" + std::to_string(index++) + (named ? " v" + number : "") +
            "\nCH: 64 0 " + number + " 0 0 120 0\n";
    for (const char *op : {"M1", "C1", "M2", "C2"}) {
      text += op + std::string(": 31 0 0 5 2 0 0 15 3 0 0\n");
    }
  }
  write_bytes(path, {text.begin(), text.end()});
}

/// Every operator is heard, at once and for as long as the key is down.
inline ym2612::Patch make_tone(std::uint8_t total_level) {
  auto patch = make_patch(7);
  for (auto &op : patch.instrument.operators) {
    op.attack_rate = 31;
    op.release_rate = 15;
    op.total_level = total_level;
    op.multiple = 1;
  }
  return patch;
}

/// Peak deviation from the signal's own mean. The chip's DAC is discontinuous
/// around zero, so an idle chip emits a small constant offset, not zeroes.
inline float ac_peak(const std::vector<std::int16_t> &pcm) {
  double sum = 0.0;
  for (const auto sample : pcm) {
    sum += sample;
  }
  const double mean = sum / static_cast<double>(pcm.size());
  double peak = 0.0;
  for (const auto sample : pcm) {
    peak = std::max(peak, std::abs(static_cast<double>(sample) - mean));
  }
  return static_cast<float>(peak / 32768.0);
}
