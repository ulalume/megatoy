#pragma once

#include "core/ascii.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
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

/// composed() for text beyond ASCII.
std::string composed_by_system(std::string_view text);

/// `text` with each letter and its marks as one character where there is one
/// (Unicode's NFC), for showing: macOS keeps them apart in file names.
/// Text that is not UTF-8 is returned as it is.
inline std::string composed(std::string_view text) {
  return megatoy::ascii::is_ascii(text) ? std::string(text)
                                        : composed_by_system(text);
}

/// Shift JIS, as Windows extends it (code page 932), in UTF-8; nothing when
/// `bytes` are not that.
std::optional<std::string> from_shift_jis(std::string_view bytes);

} // namespace platform
