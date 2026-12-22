#include "core/utf8_utils.hpp"

#include "support/test.hpp"
#include <string>

namespace {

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

} // namespace
