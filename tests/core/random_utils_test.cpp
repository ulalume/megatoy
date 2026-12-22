#include "core/random_utils.hpp"
#include "support/test.hpp"
#include <iostream>

TEST_CASE("range clamp") {
  core::Range r{0, 10};
  CHECK(r.clamp(-5) == 0);
  CHECK(r.clamp(5) == 5);
  CHECK(r.clamp(15) == 10);
  std::cout << "test_range_clamp passed" << std::endl;
}

TEST_CASE("range random") {
  core::Range r{5, 10};
  std::uint32_t seed = 12345;
  auto rng = core::make_rng(static_cast<int>(seed), seed);

  for (int i = 0; i < 100; ++i) {
    int val = r.random(rng);
    CHECK(val >= 5);
    CHECK(val <= 10);
  }
  std::cout << "test_range_random passed" << std::endl;
}

TEST_CASE("lerp") {
  CHECK(core::lerp_value(0, 10, 0.0f) == 0);
  CHECK(core::lerp_value(0, 10, 1.0f) == 10);
  CHECK(core::lerp_value(0, 10, 0.5f) == 5);
  std::cout << "test_lerp passed" << std::endl;
}
