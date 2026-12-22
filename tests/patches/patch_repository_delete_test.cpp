#include "formats/ginpkg.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/patch_metadata.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

TEST_CASE("writable storage deletes patch") {
  Library library;
  auto repository = library.open();

  const auto saved =
      repository.save_patch({}, "delete me", /*overwrite=*/true, ".dmp");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);
  CHECK(fs::exists(saved.path));

  CHECK(repository.update_patch_metadata(relative_of(repository, saved.path),
                                         {.star_rating = 5}));

  const auto entry = entry_at(repository, saved.path);
  CHECK(repository.can_edit_metadata(entry));
  CHECK(repository.can_delete_patch(entry));
  CHECK(repository.delete_patch(entry));
  CHECK(!fs::exists(saved.path));
  CHECK(repository.find_by_full_path(saved.path) == nullptr);

  CHECK(!fs::exists(patches::sidecar::path_for(saved.path)));
  CHECK(!fs::exists(saved.path.parent_path() / ".ym2612"));
}

TEST_CASE("read only storage refuses delete") {
  Library library;
  const auto builtin = library.root / "builtin";
  const auto path = builtin / "preset.dmp";
  add_patch(path);

  patches::PatchRepository repository(library.file_system, library.workspace,
                                      builtin);
  const auto entry = entry_at(repository, path);
  CHECK(!repository.can_edit_metadata(entry));
  CHECK(!repository.can_delete_patch(entry));
  CHECK(!repository.delete_patch(entry));
  CHECK(fs::exists(path));
}

TEST_CASE("builtin metadata lives outside presets") {
  Library library;
  auto &[root, folder, file_system, workspace] = library;
  const auto builtin = root / "builtin_rated";
  const auto stored = root / "config" / "builtin_presets.json";
  const auto path = builtin / "preset.dmp";
  add_patch(path);

  {
    patches::PatchRepository repository(file_system, workspace, builtin,
                                        stored);
    const auto entry = entry_at(repository, path);
    CHECK(repository.can_edit_metadata(entry));
    CHECK(!repository.can_delete_patch(entry));

    CHECK(repository.update_patch_metadata(entry.relative_path,
                                           {.star_rating = 4, .icon = "bass"}));
  }
  CHECK(fs::exists(stored));
  CHECK(!fs::exists(builtin / ".ym2612"));

  patches::PatchRepository reopened(file_system, workspace, builtin, stored);
  const auto found = entry_at(reopened, path);
  CHECK(found.metadata.has_value());
  CHECK(found.metadata->star_rating == 4);
  CHECK(found.metadata->icon == "bass");

  // Gone presets leave nothing behind, but missing ones lose nothing.
  patches::PatchRepository elsewhere(file_system, workspace,
                                     root / "no_presets", stored);
  patches::PatchRepository again(file_system, workspace, builtin, stored);
  CHECK(entry_at(again, path).metadata.has_value());
}

TEST_CASE("builtin presets show bundled metadata") {
  Library library;
  auto &[root, folder, file_system, workspace] = library;
  const auto builtin = root / "builtin_bundled";
  const auto bundled = builtin / ".ym2612" / "preset.dmp.json";
  const auto stored = root / "config" / "bundled_presets.json";
  const std::string bundled_text = R"({
  "icon": "organ",
  "role": "keys"
}
)";
  write_text(bundled, bundled_text);
  const auto path = builtin / "preset.dmp";
  add_patch(path);

  {
    patches::PatchRepository repository(file_system, workspace, builtin,
                                        stored);
    const auto found = entry_at(repository, path);
    CHECK(found.metadata.has_value());
    CHECK(found.metadata->icon == "organ");
    CHECK(!fs::exists(stored));

    auto metadata = *found.metadata;
    metadata.star_rating = 5;
    CHECK(repository.update_patch_metadata(found.relative_path, metadata));
  }
  CHECK(read_text(bundled) == bundled_text);

  patches::PatchRepository reopened(file_system, workspace, builtin, stored);
  const auto found = entry_at(reopened, path);
  CHECK(found.metadata.has_value());
  CHECK(found.metadata->icon == "organ");
  CHECK(found.metadata->star_rating == 5);
}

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

TEST_CASE("container parse cache invalidates on change") {
  Library library;
  const auto &folder = library.folder;
  const auto package = folder / "versions.ginpkg";
  const auto save_version = [&](const std::string &name) {
    ym2612::Patch patch;
    patch.name = name;
    CHECK(formats::ginpkg::save_patch(folder, patch, "versions") == package);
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

  patches::FilesystemPatchStorage storage(library.file_system, folder, "cache",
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

// The system's Trash is stood in for by a folder: what restore() does with
// a trashed entry is move it and its sidecars back.
TEST_CASE("restore from trash") {
  Library library;
  auto repository = library.open();
  const auto trash = library.root / "trash";
  fs::create_directories(trash);

  const auto saved =
      repository.save_patch({}, "lead", /*overwrite=*/true, ".dmp");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);
  CHECK(repository.update_patch_metadata(relative_of(repository, saved.path),
                                         {.star_rating = 4}));
  const auto sidecar = patches::sidecar::path_for(saved.path);
  CHECK(patches::sidecar::roots_of(saved.path) ==
        std::vector<fs::path>{sidecar});

  const auto put_in_trash = [&]() {
    patches::DeletedEntry deleted;
    deleted.path = saved.path;
    deleted.trashed = trash / "lead.dmp";
    deleted.trashed_sidecars.push_back({sidecar, trash / "lead.dmp.json"});
    fs::rename(saved.path, deleted.trashed);
    fs::rename(sidecar, deleted.trashed_sidecars[0].in_trash);
    patches::sidecar::prune_folders_of(saved.path);
    return deleted;
  };

  auto deleted = put_in_trash();
  CHECK(!fs::exists(sidecar.parent_path()));
  CHECK(repository.restore(deleted));
  CHECK(fs::exists(saved.path));
  CHECK(!fs::exists(deleted.trashed));
  CHECK(fs::exists(sidecar));
  CHECK(!fs::exists(deleted.trashed_sidecars[0].in_trash));
  CHECK(repository.find_by_full_path(saved.path) != nullptr);

  // Put back by hand first, as the Finder does: its sidecars follow.
  deleted = put_in_trash();
  fs::rename(deleted.trashed, saved.path);
  CHECK(repository.restore(deleted));
  CHECK(fs::exists(sidecar));

  // Nothing is put back over a file that has taken its place.
  deleted = put_in_trash();
  fs::copy_file(deleted.trashed, saved.path);
  CHECK(!repository.restore(deleted));
  CHECK(fs::exists(deleted.trashed));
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
  CHECK(repository.unlisted_files(entry) == std::optional<std::size_t>(2));
  // Too many to look at all of.
  CHECK(!repository.unlisted_files(entry, 3));
}

} // namespace

