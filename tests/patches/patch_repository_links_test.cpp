#include "patches/patch_repository.hpp"
#include "patches/patch_write.hpp"
#include "platform/std_file_system.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "workspace/workspace.hpp"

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
  const TempDir root;
  const auto folder = root / "patches";
  const auto elsewhere = root / "elsewhere";
  fs::create_directories(folder / "pads");
  fs::create_directories(elsewhere);
  CHECK(patches::write_patch({}, folder / "lead.dmp"));
  CHECK(patches::write_patch({}, folder / "pads" / "warm.dmp"));
  CHECK(patches::write_patch({}, elsewhere / "bell.dmp"));
  if (!link("self", folder / "self")) {
    std::cout << "No symbolic links here; skipped\n";
    return;
  }
  CHECK(link("..", folder / "pads" / "up"));
  CHECK(link(elsewhere, folder / "shared"));
  CHECK(link(folder, elsewhere / "back"));

  platform::StdFileSystem file_system;
  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(folder));
  patches::PatchRepository repository(file_system, workspace);
  repository.refresh();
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
