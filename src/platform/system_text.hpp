#pragma once

#include <cstdint>
#include <vector>

namespace platform {

/// A character's picture, in pixels. `left` is from the pen and `top` from the
/// baseline, downwards.
struct SystemGlyph {
  int left = 0;
  int top = 0;
  int width = 0;
  int height = 0;
  float advance = 0.0f;
  /// One byte a pixel, rows from the top.
  std::vector<std::uint8_t> alpha;
};

/// Draws `character` with the font the system has for it, at `em` pixels to the
/// em. The picture is empty where the system has none.
SystemGlyph draw_system_glyph(char16_t character, float em);

} // namespace platform
