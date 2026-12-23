#include "patches/patch_metadata.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>

namespace fs = std::filesystem;

namespace {

TEST_CASE("file copy") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "pads");
  add_patch(folder / "lead.dmp", 3);
  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "lead.dmp"), {.star_rating = 4}));
  repository.refresh();

  const auto file = entry_at(repository, folder / "lead.dmp");
  const auto pads = entry_at(repository, folder / "pads");
  CHECK(repository.can_copy_patch(file, pads));
  const auto copied = repository.copy_patch(file, pads, ".dmp");
  CHECK(copied.has_value());
  CHECK(*copied == folder / "pads" / "lead.dmp");
  CHECK(fs::exists(folder / "lead.dmp"));
  const auto copy = entry_at(repository, *copied);
  CHECK(copy.metadata.has_value());
  CHECK(copy.metadata->star_rating == 4);

  // Into its own folder it takes a name of its own.
  const auto root_entry = entry_at(repository, folder);
  CHECK(repository.copy_patch(file, root_entry, ".dmp") ==
        folder / "lead copy.dmp");
  CHECK(repository.copy_patch(file, root_entry, ".dmp") ==
        folder / "lead copy 2.dmp");
}

TEST_CASE("directory copy") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "low");
  add_patch(folder / "bass" / "inner" / "sub.dmp", 2);

  auto repository = library.open();

  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "bass" / "inner" / "sub.dmp"),
      {.icon = "Bass"}));
  repository.refresh();

  const auto bass = entry_at(repository, folder / "bass");
  // Not into itself, nor into anything below it.
  CHECK(!repository.can_copy_patch(bass, bass));
  CHECK(!repository.can_copy_patch(
      bass, entry_at(repository, folder / "bass" / "inner")));

  const auto copied =
      repository.copy_patch(bass, entry_at(repository, folder / "low"), "");
  CHECK(copied == folder / "low" / "bass");
  CHECK(fs::exists(folder / "bass" / "inner" / "sub.dmp"));
  const auto copy =
      entry_at(repository, folder / "low" / "bass" / "inner" / "sub.dmp");
  CHECK(copy.metadata.has_value());
  CHECK(copy.metadata->icon == "Bass");
}

TEST_CASE("across folders") {
  Library library;
  const auto &first = library.folder;
  const auto second = library.root / "second";
  const auto builtin = library.root / "builtin";
  fs::create_directories(second);
  add_patch(builtin / "preset.dmp", 1);
  add_patch(first / "a.dmp", 2);

  auto &workspace = library.workspace;
  CHECK(workspace.add(first));
  CHECK(workspace.add(second));
  set_read_only(workspace, second);
  patches::PatchRepository repository(workspace, builtin);

  const auto preset = entry_at(repository, builtin / "preset.dmp");
  const auto a = entry_at(repository, first / "a.dmp");
  const auto first_entry = entry_at(repository, first);
  CHECK(repository.copy_patch(preset, first_entry, ".dmp") ==
        first / "preset.dmp");
  CHECK(fs::exists(builtin / "preset.dmp"));

  // Nothing goes into a folder megatoy may not write in.
  CHECK(!repository.can_copy_patch(a, entry_at(repository, second)));
  CHECK(!repository.can_copy_patch(a, entry_at(repository, builtin)));
}

TEST_CASE("package version copy") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "keep");

  auto repository = library.open();

  const auto saved = repository.save_patch(make_patch(5), "pack",
                                           /*overwrite=*/true, ".ginpkg");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);
  const auto package = entry_at(repository, saved.path);
  CHECK(!package.children.empty());
  const auto latest = package.children.front();
  const auto keep = entry_at(repository, folder / "keep");

  // Nothing goes into a package.
  CHECK(!repository.can_copy_patch(latest, package));

  const auto copied = repository.copy_patch(latest, keep, ".dmp");
  CHECK(copied.has_value());
  CHECK(copied->parent_path() == folder / "keep");
  CHECK(copied->extension() == ".dmp");
  ym2612::Patch loaded;
  CHECK(repository.load_patch(entry_at(repository, *copied), loaded));
  CHECK(loaded.instrument.algorithm == 5);
}

/// A package copied whole takes along what its patches have recorded.
TEST_CASE("whole package copy") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "keep");
  add_patch(folder / "pack.ginpkg", 5);

  auto repository = library.open();
  const auto package = entry_at(repository, folder / "pack.ginpkg");
  CHECK(repository.update_patch_metadata(package.children.front().relative_path,
                                         {.star_rating = 2}));
  repository.refresh();

  const auto copied =
      repository.copy_patch(entry_at(repository, folder / "pack.ginpkg"),
                            entry_at(repository, folder / "keep"), "");
  CHECK(copied == folder / "keep" / "pack.ginpkg");
  const auto copy = entry_at(repository, *copied);
  CHECK(copy.children.front().metadata.has_value());
  CHECK(copy.children.front().metadata->star_rating == 2);
}

TEST_CASE("undo") {
  Library library;
  const auto &folder = library.folder;
  fs::create_directories(folder / "low");
  add_patch(folder / "kit" / "inner" / "x.dmp", 4);
  add_patch(folder / "snare.dmp", 6);

  auto repository = library.open();

  // A copy is taken away again, a folder with everything in it.
  const auto copied =
      repository.copy_patch(entry_at(repository, folder / "kit"),
                            entry_at(repository, folder / "low"), "");
  CHECK(copied.has_value());
  CHECK(repository.remove_copies({*copied}));
  CHECK(!fs::exists(folder / "low" / "kit"));
  CHECK(fs::exists(folder / "kit" / "inner" / "x.dmp"));

  // A deleted patch comes back with its metadata.
  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "snare.dmp"), {.star_rating = 3}));
  repository.refresh();
  const auto snare = entry_at(repository, folder / "snare.dmp");
  const auto kept = patches::keep_for_restore(snare.full_path);
  CHECK(kept.has_value());
  CHECK(repository.delete_patch(snare));
  CHECK(!fs::exists(folder / "snare.dmp"));
  CHECK(repository.restore(*kept));
  // Not over something that has taken its place since.
  CHECK(!repository.restore(*kept));
  const auto restored = entry_at(repository, folder / "snare.dmp");
  CHECK(restored.metadata.has_value());
  CHECK(restored.metadata->star_rating == 3);
  ym2612::Patch loaded;
  CHECK(repository.load_patch(restored, loaded));
  CHECK(loaded.instrument.algorithm == 6);

  // So does a folder, with everything in it, its empty folders and its
  // patches' metadata too.
  fs::create_directories(folder / "kit" / "empty");
  CHECK(repository.update_patch_metadata(
      relative_of(repository, folder / "kit" / "inner" / "x.dmp"),
      {.star_rating = 3}));
  repository.refresh();
  const auto kit = entry_at(repository, folder / "kit");
  CHECK(repository.can_delete_patch(kit));
  const auto kept_kit = patches::keep_for_restore(kit.full_path);
  CHECK(kept_kit.has_value());
  CHECK(kept_kit->is_directory);
  CHECK(repository.delete_patch(kit));
  CHECK(!fs::exists(folder / "kit"));
  CHECK(repository.restore(*kept_kit));
  CHECK(fs::is_directory(folder / "kit" / "empty"));
  const auto x = entry_at(repository, folder / "kit" / "inner" / "x.dmp");
  CHECK(x.metadata.has_value());
  CHECK(x.metadata->star_rating == 3);

  // Too large to keep: no undo offered.
  CHECK(!patches::keep_for_restore(kit.full_path, 1).has_value());

  // The workspace folder itself is only taken out of the workspace.
  CHECK(!repository.can_delete_patch(entry_at(repository, folder)));
}

TEST_CASE("files from outside") {
  Library library;
  const auto &folder = library.folder;
  const auto outside = library.root / "outside";
  add_patch(outside / "lead.dmp", 2);
  add_patch(outside / "kit" / "snare.dmp", 3);
  write_text(outside / "notes.txt", "not a patch");

  auto repository = library.open();

  std::size_t skipped = 0;
  const auto copies = repository.copy_files_in(
      {outside / "lead.dmp", outside / "kit", outside / "notes.txt"},
      entry_at(repository, folder), skipped);
  CHECK(copies.size() == 2);
  CHECK(skipped == 1);
  CHECK(fs::exists(folder / "lead.dmp"));
  CHECK(fs::exists(folder / "kit" / "snare.dmp"));
  CHECK(!fs::exists(folder / "notes.txt"));
  CHECK(fs::exists(outside / "lead.dmp"));

  // A folder brings only what a format reads, and with nothing so, it is not
  // copied at all.
  write_text(outside / "kit" / "readme.txt", "not a patch");
  write_text(outside / "docs" / "specs.txt", "not a patch");
  const auto again =
      repository.copy_files_in({outside / "kit", outside / "docs"},
                               entry_at(repository, folder), skipped);
  CHECK(again.size() == 1);
  CHECK(skipped == 1);
  CHECK(fs::exists(folder / "kit copy" / "snare.dmp"));
  CHECK(!fs::exists(folder / "kit copy" / "readme.txt"));
  CHECK(!fs::exists(folder / "docs"));
  CHECK(repository.remove_copies(again));

  CHECK(repository.remove_copies(copies));
  CHECK(!fs::exists(folder / "lead.dmp"));
  CHECK(!fs::exists(folder / "kit"));

  // Nor a folder into one inside it.
  fs::create_directories(outside / "kit" / "deeper");
  CHECK(library.workspace.add(outside));
  repository.sync_workspace();
  CHECK(repository
            .copy_files_in({outside / "kit"},
                           entry_at(repository, outside / "kit" / "deeper"),
                           skipped)
            .empty());
  CHECK(skipped == 1);
  CHECK(!fs::exists(outside / "kit" / "deeper" / "kit"));
}

} // namespace

