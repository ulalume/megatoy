#include "platform/file_manager.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <thread>

namespace fs = std::filesystem;

/// The path reaches the file manager as it is, whatever is in its name.

TEST_CASE("file manager") {
  const TempDir root;
  const auto seen = root / "seen";

#if defined(__APPLE__)
  const auto opener = root / "bin" / "open";
#else
  const auto opener = root / "bin" / "xdg-open";
#endif
  write_text(opener, "#!/bin/sh\nfor last; do :; done\n"
                     "printf '%s' \"$last\" > '" +
                         seen.string() + ".part'\nmv '" + seen.string() +
                         ".part' '" + seen.string() + "'\n");
  fs::permissions(opener, fs::perms::owner_all);
  const std::string path = (root / "bin").string() + ":" + std::getenv("PATH");
  CHECK(setenv("PATH", path.c_str(), 1) == 0);

  const auto folder = root / "a \"b\" `touch ran` $(touch ran)";
  fs::create_directories(folder);
  fs::current_path(root);
  const auto shown = [&](const fs::path &revealed) {
    fs::remove(seen);
    platform::reveal_in_file_manager(revealed);
    for (int i = 0; i < 200 && !fs::exists(seen); ++i) {
      std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return read_text(seen);
  };
#if defined(__APPLE__)
  CHECK(shown(folder / "lead.dmp") == (folder / "lead.dmp").string());
#else
  CHECK(shown(folder / "lead.dmp") == folder.string());
#endif
  CHECK(shown(folder) == folder.string());
  CHECK(!fs::exists(root / "ran"));

  fs::current_path(fs::temp_directory_path());
}
