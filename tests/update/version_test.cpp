#include "update/version.hpp"

#include "support/test.hpp"

namespace {

TEST_CASE("numeric versions") {
  CHECK(update::is_version_newer("v0.8.0", "v0.7.0") == true);
  CHECK(update::is_version_newer("v0.7.0", "0.7.0") == false);
  CHECK(update::is_version_newer("v0.6.0", "v0.7.0") == false);
  CHECK(update::is_version_newer("0.10.0", "0.9.0") == true);
  CHECK(update::is_version_newer("2.0.0", "10.0.0") == false);
}

TEST_CASE("prerelease versions") {
  CHECK(update::is_version_newer("0.7.0", "0.7.0-rc.1") == true);
  CHECK(update::is_version_newer("0.7.0-rc.2", "0.7.0-rc.1") == true);
  CHECK(update::is_version_newer("0.7.0-rc.1", "0.7.0") == false);
  CHECK(update::is_version_newer("0.7.0+server", "0.7.0+local") == false);
}

TEST_CASE("malformed versions are rejected") {
  CHECK(!update::is_version_newer("latest", "0.7.0").has_value());
  CHECK(!update::is_version_newer("0.8", "0.7.0").has_value());
  CHECK(!update::is_version_newer("0.8.0", "dev").has_value());
  CHECK(!update::is_version_newer("0.8.0-", "0.7.0").has_value());
}

} // namespace

