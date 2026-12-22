#include "patches/folder_watcher.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <chrono>
#include <filesystem>
#include <thread>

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
  const TempDir root;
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

} // namespace

