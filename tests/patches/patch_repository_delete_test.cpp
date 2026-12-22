#include "patches/patch_metadata.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>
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

} // namespace

