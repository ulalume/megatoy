#include "patches/patch_metadata.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>

namespace fs = std::filesystem;

namespace {

TEST_CASE("repository rename") {
  Library library;
  auto repository = library.open();

  auto patch = make_patch(4);
  patch.name = "embedded name must be replaced";
  const auto gin_roundtrip = repository.save_patch(patch, "roundtrip-stem",
                                                   /*overwrite=*/true, ".dmp");
  CHECK(gin_roundtrip.status == patches::SavePatchResult::Status::Success);
  ym2612::Patch roundtrip;
  CHECK(repository.load_patch(entry_at(repository, gin_roundtrip.path),
                              roundtrip));
  CHECK(roundtrip.name == "roundtrip-stem");

  const auto saved = repository.save_patch(patch, "old-name",
                                           /*overwrite=*/true, ".ginpkg");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);

  const auto collision = repository.save_patch(patch, "collision",
                                               /*overwrite=*/true, ".ginpkg");
  CHECK(collision.status == patches::SavePatchResult::Status::Success);

  const auto old_relative = relative_of(repository, saved.path);
  CHECK(repository.update_patch_metadata(old_relative, {.star_rating = 5}));
  CHECK(repository.update_patch_metadata(old_relative + "/latest",
                                         {.icon = "latest"}));

  const auto old_entry = entry_at(repository, saved.path);
  CHECK(repository.rename_patch(old_entry, "renamed"));

  const auto renamed_path =
      old_entry.full_path.parent_path() / "renamed.ginpkg";
  CHECK(!fs::exists(saved.path));
  CHECK(fs::exists(renamed_path));
  CHECK(repository.find_by_full_path(saved.path) == nullptr);
  const auto renamed_entry = entry_at(repository, renamed_path);
  CHECK(renamed_entry.name == "renamed");
  CHECK(!renamed_entry.children.empty());

  ym2612::Patch loaded;
  CHECK(repository.load_patch(renamed_entry.children.front(), loaded));
  CHECK(loaded.instrument.algorithm == 4);

  CHECK(!fs::exists(patches::sidecar::path_for(saved.path)));
  CHECK(!fs::exists(patches::sidecar::path_for(saved.path, "latest")));
  const auto renamed_exact =
      patches::sidecar::read(patches::sidecar::path_for(renamed_path));
  CHECK(renamed_exact.has_value());
  CHECK((*renamed_exact)["star_rating"] == 5);
  const auto renamed_child = patches::sidecar::read(
      patches::sidecar::path_for(renamed_path, "latest"));
  CHECK(renamed_child.has_value());
  CHECK((*renamed_child)["icon"] == "latest");
  CHECK(renamed_entry.children.front().metadata.has_value());
  CHECK(renamed_entry.children.front().metadata->icon == "latest");

  CHECK(!repository.rename_patch(renamed_entry, "collision"));
  CHECK(fs::exists(renamed_path));
  CHECK(fs::exists(collision.path));
}

// Renaming a folder is a different operation from renaming a file: the whole
// directory moves, and everything under it, sidecars included, moves with it.
TEST_CASE("directory rename") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "bass" / "deep.dmp", 6);
  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "bass" / "deep.dmp"),
      {.star_rating = 3}));

  const auto bass = entry_at(repository, folder / "bass");
  CHECK(bass.is_directory);
  CHECK(repository.can_rename_patch(bass));
  CHECK(repository.rename_patch(bass, "low"));

  CHECK(!fs::exists(folder / "bass"));
  CHECK(fs::exists(folder / "low" / "deep.dmp"));

  const auto moved = entry_at(repository, folder / "low" / "deep.dmp");
  ym2612::Patch loaded;
  CHECK(repository.load_patch(moved, loaded));
  CHECK(loaded.instrument.algorithm == 6);

  CHECK(moved.metadata.has_value());
  CHECK(moved.metadata->star_rating == 3);
  CHECK(fs::exists(folder / "low" / ".ym2612" / "deep.dmp.json"));

  // A folder's name is its whole name: the dot is not an extension to keep.
  add_patch(folder / "kit.old" / "a.dmp");
  repository.refresh();
  CHECK(
      repository.rename_patch(entry_at(repository, folder / "kit.old"), "kit"));
  CHECK(fs::exists(folder / "kit" / "a.dmp"));
  CHECK(!fs::exists(folder / "kit.old"));

  // Renaming onto a folder that is already there is refused.
  add_patch(folder / "taken" / "b.dmp");
  repository.refresh();
  CHECK(
      !repository.rename_patch(entry_at(repository, folder / "low"), "taken"));
  CHECK(fs::exists(folder / "low" / "deep.dmp"));
  CHECK(fs::exists(folder / "taken" / "b.dmp"));
}

// The workspace root is a folder too, and the one whose rename the workspace
// list has to be told about.
TEST_CASE("workspace root rename") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "lead.dmp");
  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "lead.dmp"), {.star_rating = 4}));

  const auto entry = entry_at(repository, folder);
  CHECK(repository.can_rename_patch(entry));
  CHECK(!repository.can_delete_patch(entry));

  CHECK(repository.rename_patch(entry, "sounds"));
  const auto renamed = library.root / "sounds";
  CHECK(!fs::exists(folder));
  CHECK(fs::exists(renamed / "lead.dmp"));

  // The sidecars travel inside the folder.
  const auto kept =
      patches::sidecar::read(renamed / ".ym2612" / "lead.dmp.json");
  CHECK(kept.has_value());
  CHECK((*kept)["star_rating"] == 4);

  // Until the workspace is told, it still points at the old path.
  auto &workspace = library.workspace;
  CHECK(workspace.contains(folder));
  CHECK(workspace.rename(folder, renamed));
  CHECK(!workspace.contains(folder));
  CHECK(workspace.contains(renamed));
  CHECK(workspace.folders().size() == 1);

  CHECK(repository.sync_workspace());
  CHECK(repository.find_by_full_path(renamed / "lead.dmp") != nullptr);
}

TEST_CASE("workspace rename keeps position and refuses collisions") {
  const TempDir root;
  const auto first = root / "one";
  const auto second = root / "two";
  const auto third = root / "three";
  fs::create_directories(first);
  fs::create_directories(second);
  fs::create_directories(third);

  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(first));
  CHECK(workspace.add(second));
  CHECK(workspace.add(third));
  const auto revision = workspace.revision();

  const auto *stored = workspace.find(second);
  CHECK(stored != nullptr);
  const auto stored_path = stored->path;

  // Onto a path another folder already occupies: refused, nothing moves.
  CHECK(!workspace.rename(stored_path, third));
  CHECK(workspace.revision() == revision);

  const auto renamed = root / "second";
  fs::rename(second, renamed);
  CHECK(workspace.rename(stored_path, renamed));
  CHECK(workspace.revision() != revision);

  const auto &folders = workspace.folders();
  CHECK(folders.size() == 3);
  CHECK(folders[1].name == "second");
  CHECK(workspace.contains(renamed));
  CHECK(workspace.contains(first));
  CHECK(workspace.contains(third));

  // A path nobody registered is not renamed into the list.
  CHECK(!workspace.rename(root / "never-added", root / "nope"));
}

} // namespace

