#include "support/test.hpp"
#include "system/file_manager.hpp"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>

namespace fs = std::filesystem;

/// The path reaches the file manager as it is, whatever is in its name.

TEST_CASE("file manager") {
  const auto root = fs::temp_directory_path() / "megatoy_file_manager_test";
  fs::remove_all(root);
  fs::create_directories(root / "bin");
  const auto seen = root / "seen";

#if defined(__APPLE__)
  const auto opener = root / "bin" / "open";
#else
  const auto opener = root / "bin" / "xdg-open";
#endif
  std::ofstream(opener) << "#!/bin/sh\nfor last; do :; done\n"
                        << "printf '%s' \"$last\" > '" << seen.string()
                        << ".part'\nmv '" << seen.string() << ".part' '"
                        << seen.string() << "'\n";
  fs::permissions(opener, fs::perms::owner_all);
  const std::string path = (root / "bin").string() + ":" + std::getenv("PATH");
  CHECK(setenv("PATH", path.c_str(), 1) == 0);

  const auto folder = root / "a \"b\" `touch ran` $(touch ran)";
  fs::create_directories(folder);
  fs::current_path(root);
  megatoy::system::reveal_in_file_manager(folder / "lead.dmp");
  for (int i = 0; i < 200 && !fs::exists(seen); ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  std::ifstream stream(seen);
  const std::string shown{std::istreambuf_iterator<char>(stream), {}};
#if defined(__APPLE__)
  CHECK(shown == (folder / "lead.dmp").string());
#else
  CHECK(shown == folder.string());
#endif
  CHECK(!fs::exists(root / "ran"));

  fs::current_path(fs::temp_directory_path());
  fs::remove_all(root);
}
