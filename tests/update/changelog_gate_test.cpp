#include "support/test.hpp"
#include "update/changelog_gate.hpp"

namespace {

using megatoy::ChangelogAction;
using megatoy::decide_changelog_action;

TEST_CASE("a fresh install is announced") {
  CHECK(decide_changelog_action("", "v0.8.1") == ChangelogAction::Show);
}

// An upgrade from before the change log has no stored version either, and is
// announced the same way.
TEST_CASE("an upgrade is announced") {
  CHECK(decide_changelog_action("v0.8.0", "v0.8.1") == ChangelogAction::Show);
  CHECK(decide_changelog_action("v0.6.0", "v0.8.1") == ChangelogAction::Show);
  CHECK(decide_changelog_action("0.8.0", "0.8.1") == ChangelogAction::Show);
}

TEST_CASE("the same version says nothing") {
  CHECK(decide_changelog_action("v0.8.1", "v0.8.1") ==
        ChangelogAction::Nothing);
}

// Running an older build after a newer one must not claim an update.
TEST_CASE("a downgrade is recorded but not announced") {
  CHECK(decide_changelog_action("v0.8.1", "v0.8.0") ==
        ChangelogAction::RecordOnly);
}

TEST_CASE("a version that cannot be read is recorded but not announced") {
  CHECK(decide_changelog_action("garbage", "v0.8.1") ==
        ChangelogAction::RecordOnly);
}

TEST_CASE("no current version does nothing") {
  CHECK(decide_changelog_action("v0.8.0", "") == ChangelogAction::Nothing);
  CHECK(decide_changelog_action("", "") == ChangelogAction::Nothing);
}

// The leading v is optional on either side.
TEST_CASE("the v prefix is not part of the version") {
  CHECK(decide_changelog_action("0.8.1", "v0.8.1") ==
        ChangelogAction::RecordOnly);
  CHECK(decide_changelog_action("v0.8.0", "0.8.1") == ChangelogAction::Show);
}

// A prerelease is older than the release it leads to.
TEST_CASE("a prerelease upgrading to its release is announced") {
  CHECK(decide_changelog_action("v0.9.0-beta.1", "v0.9.0") ==
        ChangelogAction::Show);
  CHECK(decide_changelog_action("v0.9.0", "v0.9.0-beta.1") ==
        ChangelogAction::RecordOnly);
}

} // namespace
