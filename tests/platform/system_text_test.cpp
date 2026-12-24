#include "platform/system_text.hpp"
#include "support/test.hpp"

#include <algorithm>

namespace {
void check_drawn(char16_t character) {
  constexpr float kEm = 26.0f;
  const auto glyph = platform::draw_system_glyph(character, kEm);
  CHECK(glyph.width > 0);
  CHECK(glyph.height > 0);
  CHECK(glyph.alpha.size() ==
        static_cast<std::size_t>(glyph.width * glyph.height));
  CHECK(*std::max_element(glyph.alpha.begin(), glyph.alpha.end()) > 200);
  CHECK(glyph.advance > kEm * 0.4f);
  CHECK(glyph.advance < kEm * 1.2f);
  // It stands on the baseline.
  CHECK(glyph.top < -kEm * 0.4f);
  CHECK(glyph.top > -kEm * 1.2f);
  CHECK(glyph.top + glyph.height > -2);
  CHECK(glyph.top + glyph.height < kEm * 0.4f);
}
} // namespace

TEST_CASE("the system's fonts draw what they have") {
  check_drawn(u'\u0416'); // Cyrillic
#if defined(__APPLE__) || defined(_WIN32)
  // These systems come with fonts for them.
  check_drawn(u'\u3042'); // hiragana
  check_drawn(u'\u65e5'); // kanji
  check_drawn(u'\ud55c'); // Hangul
#endif
}

TEST_CASE("a character no font has is not drawn") {
  CHECK(platform::draw_system_glyph(u'\uFFFE', 26.0f).alpha.empty());
}
