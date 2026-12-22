#include "patches/patch_metadata.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>

namespace fs = std::filesystem;

namespace {

TEST_CASE("file move") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "pads" / "keep.dmp", 1);
  add_patch(folder / "lead.dmp", 3);

  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "lead.dmp"),
      {.star_rating = 4, .icon = "Lead"}));

  const auto file = entry_at(repository, folder / "lead.dmp");
  const auto pads = entry_at(repository, folder / "pads");
  const auto root_entry = entry_at(repository, folder);

  // Already where it is: nothing to move.
  CHECK(!repository.can_move_patch(file, root_entry));
  CHECK(repository.can_move_patch(file, pads));
  CHECK(repository.move_patch(file, pads));

  CHECK(!fs::exists(folder / "lead.dmp"));
  CHECK(fs::exists(folder / "pads" / "lead.dmp"));
  const auto moved = entry_at(repository, folder / "pads" / "lead.dmp");
  CHECK(moved.metadata.has_value());
  CHECK(moved.metadata->star_rating == 4);

  CHECK(!fs::exists(folder / ".ym2612"));
  const auto followed =
      patches::sidecar::read(folder / "pads" / ".ym2612" / "lead.dmp.json");
  CHECK(followed.has_value());
  CHECK((*followed)["icon"] == "Lead");

  // And back up into the workspace folder itself.
  CHECK(repository.move_patch(moved, entry_at(repository, folder)));
  CHECK(fs::exists(folder / "lead.dmp"));
  CHECK(!fs::exists(folder / "pads" / "lead.dmp"));
  CHECK(fs::exists(folder / ".ym2612" / "lead.dmp.json"));
  CHECK(!fs::exists(folder / "pads" / ".ym2612"));
}

TEST_CASE("directory move") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "bass" / "deep.dmp", 6);
  add_patch(folder / "bass" / "inner" / "sub.dmp", 2);
  add_patch(folder / "low" / "x.dmp", 1);

  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "bass" / "inner" / "sub.dmp"),
      {.star_rating = 5, .icon = "Bass"}));

  const auto bass = entry_at(repository, folder / "bass");
  const auto inner = entry_at(repository, folder / "bass" / "inner");
  const auto low = entry_at(repository, folder / "low");

  // Not into itself, nor into anything below it.
  CHECK(!repository.can_move_patch(bass, bass));
  CHECK(!repository.can_move_patch(bass, inner));
  CHECK(!repository.move_patch(bass, inner));

  CHECK(repository.can_move_patch(bass, low));
  CHECK(repository.move_patch(bass, low));
  CHECK(!fs::exists(folder / "bass"));
  CHECK(fs::exists(folder / "low" / "bass" / "deep.dmp"));
  CHECK(fs::exists(folder / "low" / "bass" / "inner" / "sub.dmp"));

  const auto moved =
      entry_at(repository, folder / "low" / "bass" / "inner" / "sub.dmp");
  CHECK(moved.metadata.has_value());
  CHECK(moved.metadata->star_rating == 5);
  CHECK(moved.metadata->icon == "Bass");

  CHECK(fs::exists(folder / "low" / "bass" / "inner" / ".ym2612" /
                   "sub.dmp.json"));

  // The workspace folder itself is never moved.
  add_patch(folder / "low" / "elsewhere" / "y.dmp", 1);
  repository.refresh();
  CHECK(!repository.can_move_patch(
      entry_at(repository, folder),
      entry_at(repository, folder / "low" / "elsewhere")));
}

TEST_CASE("collision refused") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "x.dmp", 1);
  add_patch(folder / "kit" / "x.dmp", 2);
  add_patch(folder / "kit" / "drums" / "a.dmp", 3);
  add_patch(folder / "drums" / "b.dmp", 4);

  auto repository = library.open();

  const auto file = entry_at(repository, folder / "x.dmp");
  const auto kit = entry_at(repository, folder / "kit");
  CHECK(!repository.move_patch(file, kit));
  CHECK(fs::exists(folder / "x.dmp"));
  ym2612::Patch kept;
  CHECK(repository.load_patch(entry_at(repository, folder / "kit" / "x.dmp"),
                              kept));
  CHECK(kept.instrument.algorithm == 2);

  const auto drums = entry_at(repository, folder / "drums");
  CHECK(!repository.move_patch(drums, kit));
  CHECK(fs::exists(folder / "drums" / "b.dmp"));
  CHECK(fs::exists(folder / "kit" / "drums" / "a.dmp"));
  CHECK(!fs::exists(folder / "kit" / "drums" / "b.dmp"));
}

TEST_CASE("containers") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "keep" / "x.dmp", 1);

  auto repository = library.open();

  const auto saved = repository.save_patch(make_patch(5), "pack",
                                           /*overwrite=*/true, ".ginpkg");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);
  CHECK(
      repository.save_patch(make_patch(2), "loose", /*overwrite=*/true, ".dmp")
          .status == patches::SavePatchResult::Status::Success);
  CHECK(repository.update_patch_metadata(
      relative_of(repository, saved.path) + "/latest", {.star_rating = 2}));

  const auto package = entry_at(repository, saved.path);
  CHECK(package.is_directory);
  CHECK(!package.children.empty());
  const auto latest = package.children.front();
  CHECK(!latest.container_item_id.empty());
  const auto keep = entry_at(repository, folder / "keep");
  const auto loose = entry_at(repository, folder / "loose.dmp");

  // One version out of a package is not a file of its own.
  CHECK(!repository.can_move_patch(latest, keep));
  // A package lists its versions like a folder, but nothing goes into it.
  CHECK(!repository.can_move_patch(loose, package));
  CHECK(!repository.move_patch(loose, package));

  // The package file itself moves, and its versions' metadata with it.
  CHECK(repository.move_patch(package, keep));
  CHECK(fs::exists(folder / "keep" / saved.path.filename()));
  CHECK(!fs::exists(folder / ".ym2612" / saved.path.filename()));
  const auto followed = patches::sidecar::read(patches::sidecar::path_for(
      folder / "keep" / saved.path.filename(), "latest"));
  CHECK(followed.has_value());
  CHECK((*followed)["star_rating"] == 2);
  const auto moved =
      entry_at(repository, folder / "keep" / saved.path.filename());
  CHECK(!moved.children.empty());
  CHECK(moved.children.front().metadata.has_value());
  CHECK(moved.children.front().metadata->star_rating == 2);
}

TEST_CASE("cross storage refused") {
  Library library;
  const auto &first = library.folder;
  const auto second = library.root / "second";
  add_patch(first / "a.dmp", 1);
  add_patch(second / "sub" / "b.dmp", 2);

  CHECK(library.workspace.add(second));
  auto repository = library.open();

  const auto file = entry_at(repository, first / "a.dmp");
  CHECK(!repository.can_move_patch(file, entry_at(repository, second)));
  CHECK(!repository.can_move_patch(file, entry_at(repository, second / "sub")));
  CHECK(!repository.move_patch(file, entry_at(repository, second / "sub")));
  CHECK(fs::exists(first / "a.dmp"));
}

TEST_CASE("read only refused") {
  Library library;
  const auto builtin = library.root / "builtin";
  add_patch(builtin / "preset.dmp", 1);
  add_patch(builtin / "sub" / "other.dmp", 2);

  patches::PatchRepository repository(library.file_system, library.workspace,
                                      builtin);
  const auto preset = entry_at(repository, builtin / "preset.dmp");
  const auto sub = entry_at(repository, builtin / "sub");
  CHECK(!repository.can_move_patch(preset, sub));
  CHECK(!repository.move_patch(preset, sub));
  CHECK(fs::exists(builtin / "preset.dmp"));
}

} // namespace

