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
    return repository.save_patch_in(library.folder, make_patch(algorithm),
                                    "collision", overwrite, ".dmp");
  };
  using Status = patches::SaveResult::Status;
  CHECK(save(1, /*overwrite=*/true).status == Status::Success);
  CHECK(save(6, /*overwrite=*/false).status == Status::Duplicated);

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
  using Status = patches::SaveResult::Status;
  const auto saved = save_in(library.folder);
  CHECK(saved.status == Status::Success);
  CHECK(saved.path == library.folder / "lead.dmp");
  CHECK(repository.find_by_full_path(saved.path) != nullptr);
  CHECK(!fs::exists(first / "lead.dmp"));
  CHECK(save_in(library.root / "elsewhere").status == Status::Error);
}

TEST_CASE("a bank or package is parsed again once its file has changed") {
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
  CHECK(container.children.front().metadata);
  CHECK(container.children.front().metadata->star_rating == 4);
  fs::remove_all(folder / patches::sidecar::kDirectory);
  repository.refresh();
  CHECK(!entry_at(repository, package).children.front().metadata);

  patches::FilesystemPatchStorage storage(folder, "cache",
                                          /*writable=*/true);
  const auto list = [&](patches::PatchEntry before) {
    patches::ListedContainers listed;
    listed["cache/versions.ginpkg"] = std::move(before);
    std::vector<patches::PatchEntry> tree;
    storage.append_entries(tree, &listed);
    CHECK(tree.at(0).children.size() == 1);
    return tree[0].children[0];
  };
  auto listed = list({});
  CHECK(storage.containers_parsed() == 1);
  listed = list(listed);
  CHECK(listed.children.size() == 3);
  CHECK(storage.containers_parsed() == 1);

  save_version("fourth");
  repository.refresh();
  container = entry_at(repository, package);
  CHECK(container.children.size() == 4);
  CHECK(container.children.front().name == "fourth (Latest)");

  listed = list(listed);
  CHECK(storage.containers_parsed() == 2);
  CHECK(listed.full_path == package);
  CHECK(listed.children.size() == 4);
  // Another folder's, under the same label.
  listed.full_path = folder / "other" / "versions.ginpkg";
  CHECK(list(listed).full_path == package);
  CHECK(storage.containers_parsed() == 3);
}

TEST_CASE("a bank with a name that is not utf-8 is listed") {
  const TempDir root;
  auto patch = make_patch(4);
  patch.name = "\x83\x73\x83\x41"; // Shift JIS
  CHECK(formats::write_patch(patch, root / "bank.mml"));
  patch.name = "F\xfcr";
  CHECK(formats::write_patch(patch, root / "other.mml"));

  const patches::FilesystemPatchStorage storage(root, "library",
                                                /*writable=*/true);
  std::vector<patches::PatchEntry> tree;
  storage.append_entries(tree);
  CHECK(tree[0].children.at(0).children.at(0).name == "\u30d4\u30a2");
  CHECK(tree[0].children.at(1).children.at(0).name == "F\uFFFDr");
}

TEST_CASE("an entry is found by its file, its item and its own path") {
  Library library;
  const auto bank = library.folder / "songs" / "bank.opm";
  const auto solo = library.folder / "solo.dmp";
  fs::create_directories(bank.parent_path());
  add_bank(bank, {1, 2});
  add_patch(solo, 3);
  const auto repository = library.open();
  const auto name = [&](const patches::PatchEntry *entry) {
    return entry == nullptr ? "none" : entry->name;
  };
  const auto items = entry_at(repository, bank).children;
  CHECK(items.size() == 2);

  CHECK(name(repository.find_entry(patches::PatchSource{solo, {}})) == "solo");
  CHECK(name(repository.find_entry(patches::PatchSource{solo, "0_v1"})) ==
        "none");
  CHECK(name(repository.find_entry(patches::PatchSource{bank, {}})) == "v1");
  CHECK(name(repository.find_entry(patches::PatchSource{bank, "1_v2"})) ==
        "v2");
  CHECK(name(repository.find_entry(patches::PatchSource{bank, "2_v3"})) ==
        "none");
  CHECK(name(repository.find_entry(
            patches::PatchSource{bank.parent_path(), {}})) == "none");
  CHECK(name(repository.find_entry("library/solo.dmp")) == "solo");
  CHECK(name(repository.find_entry("library/songs/bank.opm")) == "v1");
  CHECK(name(repository.find_entry("library/songs/bank.opm/1_v2")) == "v2");
  CHECK(name(repository.find_entry("library/songs/bank.opm/2_v3")) == "none");
  CHECK(name(repository.find_entry("library")) == "none");
  CHECK(name(repository.find_entry("elsewhere/solo.dmp")) == "none");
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

TEST_CASE("a folder is listed by name, ignoring case") {
  Library library;
  for (const std::string name : {"presets/a.dmp", "b.dmp", "C.dmp", "a.dmp",
                                 "user/a.dmp", "Zed/a.dmp"}) {
    add_patch(library.folder / name);
  }
  std::string names;
  const auto repository = library.open();
  for (const auto &entry : repository.tree().front().children) {
    names += entry.name + " ";
  }
  CHECK(names == "user a b C Zed presets ");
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
