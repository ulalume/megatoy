#include "platform/system_text.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <string>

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

TEST_CASE("letters and their marks are joined") {
  CHECK(platform::composed("") == "");
  CHECK(platform::composed("Bass 01") == "Bass 01");
  // "ga" in katakana, "han" in Hangul and an accented e, apart and joined.
  CHECK(platform::composed("\u30ab\u3099 \u1112\u1161\u11ab e\u0301") ==
        "\u30ac \ud55c \u00e9");
  CHECK(platform::composed("\u30ac \ud55c \u00e9") == "\u30ac \ud55c \u00e9");
  CHECK(platform::composed("\xff\u30ab\u3099") == "\xff\u30ab\u3099");
}

TEST_CASE("Shift JIS becomes UTF-8") {
  using platform::from_shift_jis;
  CHECK(from_shift_jis("") == "");
  CHECK(from_shift_jis("Bass 01") == "Bass 01");
  // "piano" in katakana, in half-width katakana and a circled number.
  CHECK(from_shift_jis("\x83\x73\x83\x41\x83\x6d 1") == "\u30d4\u30a2\u30ce 1");
  CHECK(from_shift_jis("\xcb\xdf\xb1\xc9 \x87\x40") ==
        "\uff8b\uff9f\uff71\uff89 \u2460");
  // The first byte of a character without the second, or with a wrong one.
  CHECK(!from_shift_jis("\x83\x73\x83"));
  CHECK(!from_shift_jis("F\xfcr"));
}
