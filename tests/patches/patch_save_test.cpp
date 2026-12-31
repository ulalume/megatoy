#include "core/files.hpp"
#include "formats/patch_io.hpp"
#include "patches/patch_metadata.hpp"
#include "support/files.hpp"
#include "support/package.hpp"
#include "support/session_test_environment.hpp"

#include <algorithm>
#include <filesystem>

namespace {

using session_tests::LaunchedEnvironment;

TEST_CASE("workspace folder is visible") {
  LaunchedEnvironment env;
  const auto &folders = env.preferences.workspace().folders();
  CHECK(folders.size() == 1);
  CHECK(folders[0].available);
  CHECK(folders[0].writable);
  CHECK(env.preferences.workspace().default_save_folder().has_value());

  // The folder must show up as a root in the browser even while it is empty.
  const auto &tree = env.session.repository().tree();
  CHECK(!tree.empty());
  const bool found =
      std::any_of(tree.begin(), tree.end(), [&](const patches::PatchEntry &e) {
        return e.is_directory && e.full_path == env.folder;
      });
  CHECK(found);
}

// Saving must land in the workspace folder, and its metadata must end up in
// the folder's own sidecar rather than anywhere global.
TEST_CASE("save and metadata roundtrip") {
  LaunchedEnvironment env;
  env.session.current_patch().name = "workspace test";
  env.session.current_patch().instrument.algorithm = 5;

  auto &repository = env.session.repository();
  const auto saved = repository.save_patch_in(
      env.folder, env.session.current_patch(), "workspace test",
      /*overwrite=*/true, ".ginpkg");
  CHECK(saved.is_success());
  CHECK(saved.path.parent_path() == env.folder);
  CHECK(std::filesystem::exists(saved.path));

  repository.refresh();
  const auto *saved_entry = repository.find_entry(
      repository.to_relative_path(saved.path).generic_string());
  CHECK(saved_entry != nullptr);
  const auto relative = saved_entry->relative_path;

  CHECK(repository.update_patch_metadata(relative,
                                         {.star_rating = 4, .icon = "bass"}));

  // The sidecar lives beside the patch, not in the user's config directory.
  const auto sidecar = patches::sidecar::path_for_patch(
      repository.to_absolute_path(relative), env.folder);
  CHECK(sidecar.parent_path().parent_path() == env.folder / ".ym2612");
  CHECK(std::filesystem::exists(sidecar));

  repository.refresh();
  const auto *entry = repository.find_entry(relative);
  CHECK(entry != nullptr);
  const auto &stored = entry->metadata;
  CHECK(stored);
  CHECK(stored->star_rating == 4);
  CHECK(stored->icon == "bass");

  // A fresh repository over the same folder must see the ratings again --
  // that is the point of storing them next to the patches.
  megatoy::workspace::Workspace reopened;
  CHECK(reopened.add(env.folder));
  patches::PatchRepository second(reopened);
  const auto *reopened_entry = second.find_entry(relative);
  CHECK(reopened_entry != nullptr);
  const auto &reloaded = reopened_entry->metadata;
  CHECK(reloaded);
  CHECK(reloaded->star_rating == 4);
}

TEST_CASE("a copy takes the metadata of its patch and is listed once") {
  LaunchedEnvironment env;
  auto &repository = env.session.repository();
  const auto source = env.folder / "source.dmp";
  add_patch(source);
  const auto sidecar = patches::sidecar::path_for(source);
  const std::string kept =
      R"({"icon": "bell", "created_at": "2020-01-01T00:00:00Z"})";
  write_text(sidecar, kept);
  repository.refresh();
  CHECK(env.session.open_path(source, /*pinned=*/true));

  const auto save = [&](const std::string &stem) {
    const auto before = repository.revision();
    const auto saved = env.session.save_as({.folder = env.folder,
                                            .extension = ".dmp",
                                            .stem = stem,
                                            .overwrite = true});
    CHECK(saved.is_success());
    CHECK(repository.revision() == before + 1);
    return entry_at(repository, saved.path).metadata;
  };
  // Over itself, the patch keeps its own.
  CHECK(save("source")->created_at == "2020-01-01T00:00:00Z");
  CHECK(read_text(sidecar) == kept);
  const auto copied = save("copy");
  CHECK(copied->icon == "bell");
  CHECK(copied->created_at != "2020-01-01T00:00:00Z");
}

TEST_CASE("default save format is dmp") {
  LaunchedEnvironment env;
  const auto saved = env.session.repository().save_patch_in(
      env.folder, env.session.current_patch(), "default format",
      /*overwrite=*/true, {});
  CHECK(saved.is_success());
  CHECK(saved.path.extension() == ".dmp");
}

TEST_CASE("ginpkg versions appear as container items") {
  LaunchedEnvironment env;
  auto patch = env.session.current_patch();
  patch.name = "package patch";
  const auto package_path = env.folder / "versions.ginpkg";
  CHECK(formats::write_patch(patch, package_path));
  patch.instrument.algorithm = 6;
  CHECK(formats::write_patch(patch, package_path));

  env.session.repository().refresh();
  const auto *container =
      env.session.repository().find_by_full_path(package_path);
  CHECK(container != nullptr);
  CHECK(container->is_directory);
  CHECK(container->format == "ginpkg");
  CHECK(container->children.size() == 2);
  CHECK(container->children.front().container_item_id == "__current__");
  CHECK(container->children.front().source_relative_path ==
        container->relative_path);

  ym2612::Patch latest;
  ym2612::Patch previous;
  CHECK(env.session.repository().load_patch(container->children[0], latest));
  CHECK(env.session.repository().load_patch(container->children[1], previous));
  CHECK(latest.instrument.algorithm == 6);
  CHECK(previous.instrument.algorithm != latest.instrument.algorithm);

  // A package version is selected by its unique tree entry, while Save still
  // targets the shared parent package. Undo/redo must preserve both identities.
  const auto &version = container->children[1];
  set_file(env.session, package_path);
  CHECK(patch_label(env.session) == version.source_relative_path + "/latest");
  CHECK(env.session.open_or_activate(version, /*pinned=*/true));
  CHECK(file_label(env.session) == version.source_relative_path);
  CHECK(patch_label(env.session) == version.relative_path);
  const auto snapshot = env.session.capture_snapshot();
  set_file(env.session, {});
  env.session.restore_snapshot(snapshot);
  CHECK(file_label(env.session) == version.source_relative_path);
  CHECK(patch_label(env.session) == version.relative_path);
}

TEST_CASE("a damaged ginpkg lists the versions it holds") {
  LaunchedEnvironment env;
  auto patch = env.session.current_patch();
  const auto path = env.folder / "damaged.ginpkg";
  for (const char *name : {"first", "", "third"}) {
    patch.name = name;
    CHECK(formats::write_patch(patch, path));
  }
  auto files = read_package_files(path);
  CHECK(files.size() == 4);
  CHECK(files[1].first == "history.json");
  files[1].second = "damaged";
  write_package_files(path, files);

  auto &repository = env.session.repository();
  repository.refresh();
  const auto versions = entry_at(repository, path).children;
  CHECK(versions.size() == 3);
  CHECK(versions[0].name == "third (Latest)");
  CHECK(versions[1].name + ".gin" == files[3].first);
  CHECK(versions[2].name == "first");

  // A version that cannot be read is not taken for the current patch.
  files[2].second = "damaged";
  write_package_files(path, files);
  patch.name = "unread";
  CHECK(!repository.load_patch(versions[2], patch));
  CHECK(patch.name == "unread");
  CHECK(repository.load_patch(versions[0], patch));
  CHECK(patch.name == "third");
}

/// A Furnace instrument with a volume, an operator 2 AR, and an unknown macro.
/// Its operator 4 is off, which a patch does not know.
std::vector<std::uint8_t> furnace_instrument() {
  std::vector<std::uint8_t> bytes = {'F', 'I', 'N', 'S', 201,  0,    1, 0,
                                     'F', 'M', 36,  0,   0x74, 0x20, 0, 0};
  for (int op = 0; op < 4; ++op) {
    bytes.insert(bytes.end(), {0x31, 10, 31, 5, 0x40, 0x1F, 0, 0});
  }
  // The size of the headers; code, length, loop, release, mode, type, delay,
  // speed, values; and the end
  bytes.insert(bytes.end(), {'M', 'A', 23, 0, 8, 0});
  bytes.insert(bytes.end(), {0, 3, 1, 255, 0, 1, 0, 1, 127, 90, 60});
  bytes.insert(bytes.end(), {17, 1, 255, 255, 0, 1, 0, 1, 9, 255});
  bytes.insert(bytes.end(), {'O', '2', 12, 0, 8, 0});
  bytes.insert(bytes.end(), {1, 1, 255, 255, 0, 1, 0, 1, 20, 255});
  return bytes;
}

TEST_CASE("a furnace instrument keeps its macros when it is saved") {
  LaunchedEnvironment env;
  const auto path = env.folder / "lead.fui";
  const auto original = furnace_instrument();
  write_bytes(path, original);
  env.session.repository().refresh();
  CHECK(env.session.open_path(path, /*pinned=*/true));
  auto &patch = env.session.current_patch();
  CHECK(patch.macros.channel.volume.values == std::vector{127, 90, 60});
  CHECK(patch.macros.operators[1].ar.values == std::vector{20});
  const auto macros = patch.macros;

  // Only the changed byte and the name, which is the file's.
  patch.instrument.operators[0].total_level = 11;
  auto expected = original;
  expected[17] = 11;
  expected.insert(expected.end(), {'N', 'A', 5, 0, 'l', 'e', 'a', 'd', 0});
  CHECK(env.session.save_current_patch().is_success());
  CHECK(megatoy::files::read_bytes(path) == expected);

  // Under another name too, and over a file that holds other things.
  const auto copy = env.folder / "copy.fui";
  auto other = original;
  other[12] = 0x14;
  write_bytes(copy, other);
  CHECK(env.session
            .save_as({.folder = env.folder,
                      .extension = ".fui",
                      .stem = "copy",
                      .overwrite = true})
            .is_success());
  std::copy_n("copy", 4, expected.end() - 5);
  CHECK(megatoy::files::read_bytes(copy) == expected);
  CHECK(env.session.current_patch().macros == macros);

  // Also from a file outside the library.
  const TempDir outside;
  const auto dropped = outside / "dropped.fui";
  write_bytes(dropped, original);
  env.session.open_or_activate_patch(
      formats::load_patch_from_file(dropped).patches.at(0), dropped,
      /*pinned=*/true);
  CHECK(env.session
            .save_as({.folder = env.folder,
                      .extension = ".fui",
                      .stem = "kept",
                      .overwrite = false})
            .is_success());
  expected[17] = original[17];
  std::copy_n("kept", 4, expected.end() - 5);
  CHECK(megatoy::files::read_bytes(env.folder / "kept.fui") == expected);

  // Another program's change of a macro alone is a change.
  auto changed = env.session.current_patch();
  changed.macros.channel.volume.values = {1};
  CHECK(!ym2612::same_sound(changed, env.session.current_patch()));
}

TEST_CASE("a failed save names the file from its folder on") {
  LaunchedEnvironment env;
  const auto file = env.folder / "blocked.dmp";
  std::filesystem::create_directories(file / "taken");
  set_file(env.session, file);
  const auto failed = env.session.save_current_patch();
  CHECK(failed.is_error());
  CHECK(failed.error_message == "Failed to write patches/blocked.dmp");
}

// Save must not overwrite a file it cannot safely rewrite.
TEST_CASE("save in place rules") {
  LaunchedEnvironment env;
  auto &repository = env.session.repository();
  const auto saved =
      repository.save_patch_in(env.folder, env.session.current_patch(),
                               "in place", /*overwrite=*/true, ".dmp");
  CHECK(saved.is_success());
  repository.refresh();

  // A .dmp in a writable workspace folder is a single patch we can rewrite.
  set_file(env.session, saved.path);
  CHECK(env.session.can_save_in_place(env.session.active_document()));

  // A patch with no file behind it has to go through Save As.
  set_file(env.session, {});
  CHECK(!env.session.can_save_in_place(env.session.active_document()));

  // So does one instrument taken out of a bank: rewriting the file would
  // discard every other instrument in it.
  const auto bank = env.folder / "bank.mml";
  CHECK(formats::write_patch(env.session.current_patch(), bank));
  repository.refresh();
  set_file(env.session, bank);
  CHECK(!env.session.can_save_in_place(env.session.active_document()));
}

TEST_CASE("create patch in folder") {
  LaunchedEnvironment env;
  auto &session = env.session;
  // Without the preset, a new patch starts from megatoy's own defaults.
  std::filesystem::remove(env.root / "presets" / "init.dmp");
  const auto defaults = session.default_patch();

  CHECK(session.can_create_patch_in(env.folder));
  // Only a folder the workspace owns and may be written to.
  CHECK(!session.can_create_patch_in(env.root));
  CHECK(session.create_patch_in(env.root, "nowhere", ".dmp").is_error());

  const auto created = session.create_patch_in(env.folder, "brand new", ".dmp");
  CHECK(created.is_success());
  CHECK(created.path == env.folder / "brand new.dmp");
  CHECK(std::filesystem::exists(created.path));

  // What was written is the patch a fresh launch opens, named for its file.
  CHECK(session.current_patch().name == "brand new");
  CHECK(session.current_patch().global == defaults.global);
  CHECK(session.current_patch().channel == defaults.channel);
  // DMP writes detune 4, "minus zero", as the 0 it sounds like.
  auto expected_instrument = defaults.instrument;
  for (auto &op : expected_instrument.operators) {
    if (op.detune == 4) {
      op.detune = 0;
    }
  }
  CHECK(session.current_patch().instrument == expected_instrument);

  // And it is open and selected exactly as a click in the browser leaves it.
  const auto relative = env.relative(created.path);
  CHECK(file_label(session) == relative);
  CHECK(patch_label(session) == relative);
  CHECK(!session.is_modified());
  CHECK(session.repository().find_by_full_path(created.path) != nullptr);

  // The name is taken in the format that claimed it, and free in any other.
  CHECK(session.create_patch_in(env.folder, "brand new", ".dmp").is_error());
  CHECK(session.create_patch_in(env.folder, "brand new", ".fui").is_success());

  // Names the filesystem would not take are refused before anything is
  // written, and nothing is left behind.
  CHECK(session.create_patch_in(env.folder, "", ".dmp").is_error());
  CHECK(session.create_patch_in(env.folder, "bad/name", ".dmp").is_error());
  CHECK(!std::filesystem::exists(env.folder / "bad"));

  // A folder nested inside a workspace folder is writable too.
  const auto nested = env.folder / "nested";
  std::filesystem::create_directories(nested);
  session.repository().refresh();
  CHECK(session.can_create_patch_in(nested));
  const auto in_nested = session.create_patch_in(nested, "deep", ".dmp");
  CHECK(in_nested.is_success());
  CHECK(in_nested.path == nested / "deep.dmp");
  CHECK(patch_label(session) == env.relative(in_nested.path));
}

} // namespace

