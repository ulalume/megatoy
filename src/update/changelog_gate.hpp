#pragma once

#include <string_view>

namespace megatoy {

enum class ChangelogAction {
  /// Say nothing and leave the stored version alone.
  Nothing,
  /// Remember this version without telling the user about it.
  RecordOnly,
  /// Announce it, and remember the version.
  Show,
};

/// Whether to announce the change log at startup: for an upgrade, and where
/// no version is stored, a fresh install or a build before the change log.
/// The caller records the version whatever the answer, or it asks each time.
ChangelogAction decide_changelog_action(std::string_view stored_version,
                                        std::string_view current_version);

} // namespace megatoy
