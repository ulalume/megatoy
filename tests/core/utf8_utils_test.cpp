#include "core/utf8_utils.hpp"

#include "support/test.hpp"
#include <string>

namespace {

TEST_CASE("the compiler writes characters as UTF-8") {
  CHECK(std::string("\u00d7") == "\xc3\x97");
}

TEST_CASE("truncation keeps whole characters") {
  using megatoy::utf8::truncate;

  CHECK(truncate("ASCII patch", 63) == "ASCII patch");

  std::string japanese = "A";
  std::string expected = "A";
  for (int index = 0; index < 21; ++index) {
    japanese += "名";
    if (index < 20) {
      expected += "名";
    }
  }
  CHECK(japanese.size() == 64);
  CHECK(expected.size() == 61);
  CHECK(truncate(japanese, 63) == expected);
}

TEST_CASE("an incomplete last character is trimmed") {
  std::string corrupted = "有効";
  corrupted.push_back(static_cast<char>(0xe5));
  CHECK(megatoy::utf8::trim_incomplete_suffix(corrupted) == "有効");
}

TEST_CASE("bytes that are not utf-8 are replaced") {
  using megatoy::utf8::replace_invalid;
  const std::string mark = "\xEF\xBF\xBD";

  for (const char *valid : {"", "Lead", "有効", "é", "\xF0\x9F\x8E\xB9"}) {
    CHECK(replace_invalid(valid) == valid);
  }
  // Shift JIS, whose second bytes can be ASCII.
  CHECK(replace_invalid("\x83\x73\x83\x41 1") == mark + "s" + mark + "A 1");
  CHECK(replace_invalid("a\xE6\x9C") == "a" + mark + mark);
  // An overlong slash, a surrogate and a code point past the last one.
  CHECK(replace_invalid("\xC0\xAF") == mark + mark);
  CHECK(replace_invalid("\xED\xA0\x80") == mark + mark + mark);
  CHECK(replace_invalid("\xF4\x90\x80\x80") == mark + mark + mark + mark);
}

} // namespace
