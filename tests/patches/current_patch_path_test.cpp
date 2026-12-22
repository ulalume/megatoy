#include "core/status.hpp"
#include "formats/patch_registry.hpp"
#include "support/session_test_environment.hpp"

#include <filesystem>
#include <string>

namespace {

using session_tests::LaunchedEnvironment;

TEST_CASE("current patch rename preserves clean identity") {
  LaunchedEnvironment env;
  auto patch = env.session.current_patch();
  patch.name = "embedded old name";
  const auto source_path = env.folder / "session-old.dmp";
  CHECK(patches::write_patch(patch, source_path));
  env.session.repository().refresh();

  const auto entry = env.entry_at(source_path);
  ym2612::Patch loaded;
  CHECK(env.session.repository().load_patch(entry, loaded));
  env.session.set_current_patch(loaded, entry.relative_path);
  CHECK(env.session.current_patch().name == "session-old");
  CHECK(env.session.current_patch_is_user_patch());
  CHECK(!env.session.is_modified());

  env.session.current_patch().name = "format metadata changed";
  CHECK(env.session.is_modified());
  CHECK(env.session.current_patch_is_user_patch());
  env.session.mark_as_clean();

  CHECK(env.session.rename_patch(entry, "session-new"));
  CHECK(!std::filesystem::exists(source_path));
  CHECK(std::filesystem::exists(env.folder / "session-new.dmp"));
  CHECK(std::filesystem::path(env.session.current_patch_path()).stem() ==
        "session-new");
  CHECK(env.session.current_patch().name == "session-new");
  CHECK(env.session.capture_snapshot().original_patch.name == "session-new");
  CHECK(!env.session.is_modified());
}

TEST_CASE("current patch path recording") {
  LaunchedEnvironment env;
  env.preferences.set_last_patch_path("patches/remembered.dmp");
  const auto url_patch = env.session.current_patch();
  env.session.set_current_patch(url_patch, {},
                                patches::PatchSession::RememberPatchPath::No);
  CHECK(env.preferences.last_patch_path() == "patches/remembered.dmp");

  const auto source_path = env.folder / "recorded.dmp";
  env.session.set_current_patch_path(source_path);
  CHECK(env.preferences.last_patch_path() == env.relative(source_path));

  env.session.set_current_patch_path({});
  CHECK(env.preferences.last_patch_path().empty());
}

// Renaming a folder that holds the current patch has to carry the patch with
// it, and renaming an unrelated one has to leave it alone.
TEST_CASE("folder rename follows the current patch") {
  LaunchedEnvironment env;
  const auto folder = env.folder / "pads";
  const auto source_path = folder / "warm.dmp";
  add_patch(source_path);
  add_patch(env.folder / "elsewhere" / "x.dmp");
  env.session.repository().refresh();

  const auto found = env.entry_at(source_path);
  ym2612::Patch loaded;
  CHECK(env.session.repository().load_patch(found, loaded));
  env.session.set_current_patch(loaded, found.relative_path);
  const auto path_before = env.session.current_patch_path();
  CHECK(!path_before.empty());

  // An unrelated folder: the current patch keeps the path it had.
  CHECK(env.session.rename_patch(env.entry_at(env.folder / "elsewhere"),
                                 "somewhere"));
  CHECK(env.session.current_patch_path() == path_before);

  // The folder it lives in: the path follows.
  const auto pads = env.entry_at(folder);
  CHECK(pads.is_directory);
  CHECK(env.session.rename_patch(pads, "warm pads"));

  CHECK(!std::filesystem::exists(folder));
  CHECK(std::filesystem::exists(env.folder / "warm pads" / "warm.dmp"));
  CHECK(env.session.current_patch_path() != path_before);
  CHECK(std::filesystem::path(env.session.current_patch_path())
            .parent_path()
            .filename() == "warm pads");
  CHECK(env.session.current_patch().name == "warm");
}

// Moving the folder that holds the current patch, or the patch itself, has to
// carry the editor's path, the browser selection and the remembered path.
TEST_CASE("move follows the current patch") {
  LaunchedEnvironment env;
  auto &repository = env.session.repository();
  const auto crate = env.folder / "crate";
  const auto shelf = env.folder / "shelf";
  add_patch(crate / "strings" / "violin.dmp");
  add_patch(shelf / "filler.dmp");
  CHECK(formats::PatchRegistry::instance()
            .save_package(".ginpkg", crate / "strings", "cello",
                          env.session.current_patch())
            .has_value());
  repository.refresh();

  CHECK(env.session.load_patch_from_entry(
      env.entry_at(crate / "strings" / "violin.dmp")));

  const auto strings = env.entry_at(crate / "strings");
  const auto shelf_entry = env.entry_at(shelf);
  CHECK(env.session.can_move_patch(strings, shelf_entry));
  CHECK(env.session.move_patch(strings, shelf_entry));

  const auto moved_violin = shelf / "strings" / "violin.dmp";
  CHECK(std::filesystem::exists(moved_violin));
  CHECK(!std::filesystem::exists(crate / "strings"));
  const auto expected = env.relative(moved_violin);
  CHECK(env.session.current_patch_path() == expected);
  CHECK(env.session.current_patch_selection_path() == expected);
  CHECK(env.preferences.last_patch_path() == expected);
  CHECK(env.session.current_patch().name == "violin");

  // The current patch itself, back up to the workspace folder.
  const auto root_entry = env.entry_at(env.folder);
  CHECK(env.session.move_patch(env.entry_at(moved_violin), root_entry));
  const auto at_root = env.relative(env.folder / "violin.dmp");
  CHECK(env.session.current_patch_path() == at_root);
  CHECK(env.preferences.last_patch_path() == at_root);

  // One version out of a package: the selection keeps naming that version.
  const auto package = env.entry_at(shelf / "strings" / "cello.ginpkg");
  CHECK(!package.children.empty());
  const auto version = package.children.back();
  CHECK(env.session.load_patch_from_entry(version));
  const auto suffix =
      version.relative_path.substr(package.relative_path.size());
  CHECK(env.session.current_patch_selection_path() ==
        package.relative_path + suffix);

  CHECK(env.session.move_patch(env.entry_at(shelf / "strings"),
                               env.entry_at(crate)));
  const auto package_now = env.relative(crate / "strings" / "cello.ginpkg");
  CHECK(env.session.current_patch_path() == package_now);
  CHECK(env.session.current_patch_selection_path() == package_now + suffix);
  CHECK(env.preferences.last_patch_path() == package_now);

  // A workspace folder is not something to move.
  CHECK(!env.session.can_move_patch(root_entry, env.entry_at(crate)));
}

// A workspace folder is registered by path, so renaming one has to move the
// registration with it or the folder comes back missing.
TEST_CASE("removed copies leave their documents unsaved") {
  LaunchedEnvironment env;
  auto &repository = env.session.repository();
  const auto shelf = env.folder / "shelf";
  add_patch(env.folder / "violin.dmp");
  add_patch(env.folder / "strings" / "cello.dmp");
  add_patch(shelf / "kept.dmp");
  repository.refresh();

  const auto copy_into_shelf = [&](const std::filesystem::path &source) {
    const auto copied = repository.copy_patch(env.entry_at(source),
                                              env.entry_at(shelf), ".dmp");
    CHECK(copied.has_value());
    return *copied;
  };
  const auto file_copy = copy_into_shelf(env.folder / "violin.dmp");
  const auto folder_copy = copy_into_shelf(env.folder / "strings");

  // One document on each copy, and one on a file that stays.
  const auto on_file = env.open(env.relative(file_copy)).id();
  const auto on_folder = env.open(env.relative(folder_copy / "cello.dmp")).id();
  const auto on_kept = env.open(env.relative(shelf / "kept.dmp")).id();

  CHECK(env.session.remove_copies({file_copy, folder_copy}));
  CHECK(!std::filesystem::exists(file_copy));
  CHECK(!std::filesystem::exists(folder_copy));
  CHECK(env.session.find_document(on_file)->path().empty());
  CHECK(env.session.find_document(on_folder)->path().empty());
  CHECK(env.session.find_document(on_kept)->path() ==
        env.relative(shelf / "kept.dmp"));
  CHECK(std::filesystem::exists(env.folder / "violin.dmp"));
  CHECK(std::filesystem::exists(env.folder / "strings" / "cello.dmp"));
}

TEST_CASE("workspace root rename follows the preference") {
  LaunchedEnvironment env;
  const auto entry = env.entry_at(env.folder);
  CHECK(entry.is_directory);
  CHECK(env.preferences.workspace().contains(env.folder));

  CHECK(env.session.rename_patch(entry, "sound library"));

  const auto renamed = env.root / "sound library";
  CHECK(!std::filesystem::exists(env.folder));
  CHECK(std::filesystem::exists(renamed));

  CHECK(!env.preferences.workspace().contains(env.folder));
  CHECK(env.preferences.workspace().contains(renamed));
  CHECK(env.preferences.workspace().folders().size() == 1);

  // And the repository is looking at the new location.
  CHECK(env.session.repository().find_by_full_path(renamed) != nullptr);
}

TEST_CASE("restore last patch") {
  LaunchedEnvironment env;
  auto patch = env.session.current_patch();
  patch.name = "embedded name";
  patch.instrument.algorithm = 6;
  const auto source_path = env.folder / "restored.dmp";
  CHECK(patches::write_patch(patch, source_path));
  env.session.repository().refresh();

  const auto relative = env.relative(source_path);
  env.preferences.set_last_patch_path(relative);
  CHECK(env.session.restore_patch(env.preferences.last_patch_path()));
  CHECK(env.session.current_patch_path() == relative);
  CHECK(env.session.current_patch_selection_path() == relative);
  CHECK(env.session.current_patch().name == "restored");
  CHECK(env.session.current_patch().instrument.algorithm == 6);
  CHECK(!env.session.is_modified());

  const auto package_path = env.folder / "restored-package.ginpkg";
  CHECK(patches::write_patch(patch, package_path));
  env.session.repository().refresh();
  const auto package_relative = env.relative(package_path);
  env.preferences.set_last_patch_path(package_relative);
  CHECK(env.session.restore_patch(env.preferences.last_patch_path()));
  CHECK(env.session.current_patch_path() == package_relative);
  CHECK(env.session.current_patch_selection_path() ==
        package_relative + "/latest");
  CHECK(!env.session.is_modified());
}

TEST_CASE("missing last patch falls back silently") {
  LaunchedEnvironment env;
  const auto fallback = env.session.capture_snapshot();
  const std::string missing = "patches/missing.dmp";
  env.preferences.set_last_patch_path(missing);
  megatoy::status::clear();

  CHECK(!env.session.restore_patch(env.preferences.last_patch_path()));
  CHECK(env.session.capture_snapshot() == fallback);
  CHECK(env.preferences.last_patch_path() == missing);
  CHECK(megatoy::status::entries().empty());
}

TEST_CASE("patch snapshot roundtrip") {
  LaunchedEnvironment env;
  auto before = env.session.capture_snapshot();
  env.session.current_patch().name = "modified";
  env.session.restore_snapshot(before);
  CHECK(env.session.current_patch().name == before.patch.name);
}

TEST_CASE("session path survives workspace relabel") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto second = env.root / "second" / "patches";
  std::filesystem::create_directories(second);
  CHECK(env.preferences.add_workspace_folder(second));
  session.sync_workspace();

  const auto saved = session.repository().save_patch_in(
      second, {}, "same name", /*overwrite=*/true, ".dmp");
  CHECK(saved.status == patches::SavePatchResult::Status::Success);
  session.set_current_patch_path(saved.path);
  const auto before = session.current_patch_path();
  CHECK(session.repository().to_absolute_path(before) == saved.path);

  CHECK(env.preferences.remove_workspace_folder(env.folder));
  session.sync_workspace();
  CHECK(session.current_patch_path() != before);
  CHECK(!session.current_patch_path().empty());
  CHECK(session.repository().to_absolute_path(session.current_patch_path()) ==
        saved.path);
}

} // namespace

