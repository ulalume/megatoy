#include "formats/ginpkg.hpp"
#include "patches/background_folder_scan.hpp"
#include "patches/patch_repository.hpp"
#include "patches/patch_write.hpp"
#include "workspace/workspace.hpp"
#include "ym2612/patch.hpp"

#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

namespace {

namespace fs = std::filesystem;
namespace scan = patches::background_folder_scan;

ym2612::Patch sample_patch(std::string name) {
  ym2612::Patch patch;
  patch.name = std::move(name);
  patch.instrument.algorithm = 3;
  patch.instrument.feedback = 5;
  return patch;
}

struct Library {
  fs::path folder;
  fs::path container;
  std::size_t file_count = 0;

  std::string label() const { return folder.filename().string(); }
};

Library make_library(const fs::path &root, const std::string &name) {
  Library library;
  library.folder = root / name;
  std::error_code error;
  fs::create_directories(library.folder, error);
  CHECK(!error);

  const auto package = library.folder / "bank.ginpkg";
  CHECK(formats::ginpkg::save_patch(package, sample_patch("Warmed")));
  library.container = package.lexically_normal();
  library.file_count = 1;

  // Single-patch files: the walk lists them without opening them, which is
  // what makes them padding for the file counter and nothing else.
  for (const auto *stem : {"lead", "bass"}) {
    CHECK(formats::write_patch(sample_patch(stem),
                               library.folder / (std::string(stem) + ".dmp")));
    ++library.file_count;
  }
  return library;
}

TEST_CASE("a scan lists the folder and counts what it reads") {
  const TempDir root;
  const auto library = make_library(root, "library");
  scan::ScanProgress progress;
  const auto tree = scan::scan(library.folder, library.label(), progress);
  CHECK(progress.files_seen.load() == library.file_count);
  CHECK(progress.containers_parsed.load() == 1);
  CHECK(tree.size() == 1);
  CHECK(tree[0].children.size() == library.file_count);
}

TEST_CASE("a folder scanned before it joins is not parsed again") {
  const TempDir root;
  const auto library = make_library(root, "library");
  const auto listed_name = [&](const std::string &label) {
    megatoy::workspace::Workspace workspace;
    patches::PatchRepository repository(workspace);
    scan::ScanProgress progress;
    auto tree = scan::scan(library.folder, label, progress);
    for (auto &entry : tree[0].children) {
      if (entry.is_directory) {
        entry.children[0].name = "as scanned";
      }
    }
    CHECK(workspace.add(library.folder));
    repository.reuse(std::move(tree));
    CHECK(repository.sync_workspace());
    return repository.find_entry(patches::PatchSource{library.container, {}})
        ->name;
  };
  CHECK(listed_name(library.label()) == "as scanned");
  CHECK(listed_name("another label") == "Warmed (Latest)");
}

TEST_CASE("cancel stops the walk") {
  const TempDir root;
  const auto library = make_library(root, "library");
  scan::ScanProgress progress;
  progress.cancel.store(true);
  scan::scan(library.folder, library.label(), progress);
  CHECK(progress.files_seen.load() <= 1);
  CHECK(progress.containers_parsed.load() == 0);
}

} // namespace
