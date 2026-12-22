#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>
#include <iostream>
#include <system_error>

namespace fs = std::filesystem;

namespace {

bool link(const fs::path &target, const fs::path &at) {
  std::error_code ec;
  fs::create_directory_symlink(target, at, ec);
  return !ec;
}

/// A link to a folder is followed, unless it leads back to one it lies in.
TEST_CASE("links that lead back are passed over") {
  Library library;
  const auto &folder = library.folder;
  const auto elsewhere = library.root / "elsewhere";
  add_patch(folder / "lead.dmp");
  add_patch(folder / "pads" / "warm.dmp");
  add_patch(elsewhere / "bell.dmp");
  if (!link("self", folder / "self")) {
    std::cout << "No symbolic links here; skipped\n";
    return;
  }
  CHECK(link("..", folder / "pads" / "up"));
  CHECK(link(elsewhere, folder / "shared"));
  CHECK(link(folder, elsewhere / "back"));

  const auto repository = library.open();
  const auto listed = [&](const fs::path &path) {
    return repository.find_by_full_path(folder / path) != nullptr;
  };
  CHECK(listed("lead.dmp"));
  CHECK(listed("pads/warm.dmp"));
  CHECK(listed("shared/bell.dmp"));
  CHECK(!listed("self"));
  CHECK(!listed("pads/up"));
  CHECK(!listed("shared/back"));
}

} // namespace
