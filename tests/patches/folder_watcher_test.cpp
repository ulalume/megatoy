#include "patches/folder_watcher.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

/// Whether the watcher reports a settled change within `limit`.
bool reports_within(patches::FolderWatcher &watcher,
                    std::chrono::milliseconds limit) {
  const auto end = std::chrono::steady_clock::now() + limit;
  while (std::chrono::steady_clock::now() < end) {
    if (watcher.take_settled_change(50ms)) {
      return true;
    }
    std::this_thread::sleep_for(20ms);
  }
  return false;
}

TEST_CASE("a change below a watched folder is reported") {
  const TempDir temp;
  const auto root = temp / u"\u97f3\u8272";
  fs::create_directories(root / "deep" / "er");

  patches::FolderWatcher watcher;
  watcher.watch({root});
  // Notices of the folders just made can still arrive; they are let go.
  std::this_thread::sleep_for(600ms);
  watcher.take_settled_change(0ms);

  write_text(root / "deep" / "er" / "lead.gin", "x");
  CHECK(reports_within(watcher, 5s));
  CHECK(!watcher.take_settled_change(0ms));

  // Hidden entries, such as Finder's and megatoy's own, are not changes.
  write_text(root / ".DS_Store", "x");
  fs::create_directories(root / "deep" / "er" / ".ym2612");
  write_text(root / "deep" / "er" / ".ym2612" / "lead.gin.json", "x");
  CHECK(!reports_within(watcher, 1500ms));
}

TEST_CASE("a change during a pause is reported after it") {
  const TempDir root;
  patches::FolderWatcher watcher;
  watcher.watch({root});
  std::this_thread::sleep_for(600ms);
  watcher.take_settled_change(0ms);
  {
    const patches::FolderWatcher::Pause pause(watcher);
    write_text(root / "lead.gin", "x");
  }
  CHECK(reports_within(watcher, 5s));

  // The folders are watched again.
  std::this_thread::sleep_for(600ms);
  watcher.take_settled_change(0ms);
  write_text(root / "bass.gin", "x");
  CHECK(reports_within(watcher, 5s));
}

// Several watchers, so that some thread is all but sure to be reading what was
// written when the rename comes.
TEST_CASE("a folder written to can be renamed during a pause") {
  const TempDir root;
  for (int round = 0; round < 10; ++round) {
    const auto folder = root / std::to_string(round);
    fs::create_directory(folder);
    std::array<patches::FolderWatcher, 8> watchers;
    for (auto &watcher : watchers) {
      watcher.watch({folder});
    }
    fs::create_directory(folder / ".ym2612");
    write_text(folder / ".ym2612" / "lead.gin.json", "x");

    std::vector<std::unique_ptr<patches::FolderWatcher::Pause>> pauses;
    for (auto &watcher : watchers) {
      pauses.push_back(
          std::make_unique<patches::FolderWatcher::Pause>(watcher));
    }
    std::error_code ec;
    fs::rename(folder, root / ("renamed " + std::to_string(round)), ec);
    CHECK(ec == std::error_code{});
  }
}

} // namespace

