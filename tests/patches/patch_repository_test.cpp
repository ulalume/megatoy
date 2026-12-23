#include "formats/ginpkg.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

TEST_CASE("duplicate save requires overwrite") {
  Library library;
  auto repository = library.open();

  const auto save = [&](int algorithm, bool overwrite) {
    return repository.save_patch(make_patch(algorithm), "collision", overwrite,
                                 ".dmp");
  };
  using Status = patches::SavePatchResult::Status;
  CHECK(save(1, /*overwrite=*/true).status == Status::Success);
  CHECK(save(6, /*overwrite=*/false).status == Status::Duplicate);

  const auto overwritten = save(6, /*overwrite=*/true);
  CHECK(overwritten.status == Status::Success);
  ym2612::Patch loaded;
  CHECK(repository.load_patch(entry_at(repository, overwritten.path), loaded));
  CHECK(loaded.instrument.algorithm == 6);
}

TEST_CASE("a patch is saved in the folder asked for") {
  Library library;
  const auto first = library.root / "first";
  fs::create_directories(first);
  CHECK(library.workspace.add(first));
  auto repository = library.open();

  const auto save_in = [&](const fs::path &folder) {
    return repository.save_patch_in(folder, make_patch(1), "lead",
                                    /*overwrite=*/false, ".dmp");
  };
  using Status = patches::SavePatchResult::Status;
  const auto saved = save_in(library.folder);
  CHECK(saved.status == Status::Success);
  CHECK(saved.path == library.folder / "lead.dmp");
  CHECK(repository.find_by_full_path(saved.path) != nullptr);
  CHECK(!fs::exists(first / "lead.dmp"));
  CHECK(save_in(library.root / "elsewhere").status == Status::Unsupported);
}

TEST_CASE("container parse cache invalidates on change") {
  Library library;
  const auto &folder = library.folder;
  const auto package = folder / "versions.ginpkg";
  const auto save_version = [&](const std::string &name) {
    ym2612::Patch patch;
    patch.name = name;
    CHECK(formats::ginpkg::save_patch(package, patch));
  };
  save_version("first");
  save_version("second");
  save_version("third");

  auto repository = library.open();
  auto container = entry_at(repository, package);
  CHECK(container.children.size() == 3);
  CHECK(container.children.front().name == "third (Latest)");

  CHECK(repository.update_patch_metadata(
      container.children.front().relative_path, {.star_rating = 4}));

  repository.refresh();
  container = entry_at(repository, package);
  CHECK(container.children.size() == 3);
  CHECK(container.children.front().metadata.has_value());
  CHECK(container.children.front().metadata->star_rating == 4);

  patches::FilesystemPatchStorage storage(folder, "cache",
                                          /*writable=*/true);
  std::vector<patches::PatchEntry> tree;
  storage.append_entries(tree);
  CHECK(storage.container_parse_count_for_testing() == 1);
  tree.clear();
  storage.append_entries(tree);
  CHECK(storage.container_parse_count_for_testing() == 1);

  save_version("fourth");
  repository.refresh();
  container = entry_at(repository, package);
  CHECK(container.children.size() == 4);
  CHECK(container.children.front().name == "fourth (Latest)");

  tree.clear();
  storage.append_entries(tree);
  CHECK(storage.container_parse_count_for_testing() == 2);
  CHECK(tree.size() == 1);
  CHECK(tree.front().children.size() == 1);
  CHECK(tree.front().children.front().full_path == package);
  CHECK(tree.front().children.front().children.size() == 4);
}

TEST_CASE("repository revision tracks refresh") {
  Library library;
  auto repository = library.open();
  const auto initial = repository.revision();

  CHECK(!repository.sync_workspace());
  CHECK(repository.revision() == initial);
  (void)repository.tree();
  CHECK(repository.revision() == initial);

  repository.refresh();
  CHECK(repository.revision() > initial);
  const auto after_refresh = repository.revision();
  CHECK(repository.revision() == after_refresh);
}

TEST_CASE("a missing watched folder is a change once") {
  Library library;
  const auto builtin = library.root / "builtin";
  patches::PatchRepository repository(library.workspace, builtin);
  CHECK(!repository.has_directory_changed());

  fs::create_directories(builtin);
  CHECK(repository.has_directory_changed());
  repository.refresh();
  CHECK(!repository.has_directory_changed());

  fs::remove(builtin);
  CHECK(repository.has_directory_changed());
  repository.refresh();
  CHECK(!repository.has_directory_changed());
}

TEST_CASE("scan lists folders that hold nothing") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "fresh");
  write_text(folder / "finder" / ".DS_Store", "x");
  write_text(folder / "samples" / "a.wav", "RIFF");
  const auto empty_root = library.root / "empty root";
  fs::create_directories(empty_root);

  CHECK(library.workspace.add(empty_root));
  const auto repository = library.open();
  const auto listed = [&](const fs::path &path) {
    const auto entry = entry_at(repository, path);
    CHECK(entry.name == path.filename().string());
    return entry;
  };

  CHECK(!listed(folder).holds_nothing);

  // Nothing on disk, or nothing but dotfiles: listed, and flagged.
  CHECK(listed(folder / "fresh").is_directory);
  CHECK(listed(folder / "fresh").holds_nothing);
  CHECK(listed(folder / "finder").holds_nothing);

  // Only files megatoy does not read: left out.
  CHECK(repository.find_by_full_path(folder / "samples") == nullptr);

  CHECK(listed(empty_root).holds_nothing);
}

TEST_CASE("unlisted files") {
  Library library;
  const auto folder = library.folder / "mixed";
  add_patch(folder / "bass.dmp");
  add_patch(folder / "inner" / "bass.dmp");
  for (const auto &other : {folder / "notes.txt", folder / "inner" / "take.wav",
                            folder / ".DS_Store", folder / "Thumbs.db",
                            folder / ".hidden" / "secret.txt"}) {
    write_text(other, "x");
  }

  const auto repository = library.open();
  const auto entry = entry_at(repository, folder);
  CHECK(patches::unlisted_files(entry.full_path) ==
        std::optional<std::size_t>(2));
  // Too many to look at all of.
  CHECK(!patches::unlisted_files(entry.full_path, 3));
}

} // namespace
