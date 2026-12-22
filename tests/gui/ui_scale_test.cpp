#include "gui/ui_scale.hpp"
#include "support/test.hpp"

namespace {

using namespace ui::scale;

TEST_CASE("auto follows the display") {
  CHECK(resolve(kAuto, 1.0f) == 1.0f);
  CHECK(resolve(kAuto, 1.5f) == 1.5f);
  CHECK(resolve(kAuto, 2.0f) == 2.0f);
}

TEST_CASE("auto falls back when the display is unknown") {
  CHECK(resolve(kAuto, 0.0f) == kMin);
  CHECK(resolve(kAuto, -1.0f) == kMin);
}

TEST_CASE("an explicit choice wins over the display") {
  CHECK(resolve(1.0f, 2.0f) == 1.0f);
  CHECK(resolve(3.0f, 1.0f) == 3.0f);
}

TEST_CASE("out of range values are clamped") {
  CHECK(resolve(0.25f, 1.0f) == kMin);
  CHECK(resolve(10.0f, 1.0f) == kMax);
  CHECK(resolve(kAuto, 8.0f) == kMax);
}

TEST_CASE("every offered choice survives resolution") {
  for (const float factor : kChoices) {
    CHECK(resolve(factor, 1.0f) == factor);
  }
}

} // namespace

