#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

/// Fontconfig keeps offsets in place of pointers, which the leak check of the
/// address sanitizer cannot follow.
extern "C" const char *__lsan_default_suppressions() {
  return "leak:libfontconfig\n";
}
