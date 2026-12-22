#pragma once

#define DOCTEST_CONFIG_NO_SHORT_MACRO_NAMES
#include <doctest/doctest.h>

#define TEST_CASE(name) DOCTEST_TEST_CASE(name)

/// Ends the test case where it fails, as what follows relies on it. Throws, so
/// another thread or a callback of a C library uses DOCTEST_CHECK.
#define CHECK(...) DOCTEST_REQUIRE(__VA_ARGS__)
