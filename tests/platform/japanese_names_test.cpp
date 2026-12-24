#include "core/utf8_utils.hpp"
#include "formats/ginpkg.hpp"
#include "patches/background_folder_scan.hpp"
#include "patches/persistent_parse_cache.hpp"
#include "platform/path_service.hpp"
#include "preferences/preference_manager.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using megatoy::utf8::from_path;

namespace {

// UTF-16 makes the same path whatever the code pages of the compiler and the
// system are.
const fs::path kFolder = u"\u97f3\u8272";
const fs::path kPatch = u"\u4f4e\u97f3.dmp";
const fs::path kPackage = u"\u4f4e\u97f3.ginpkg";

TEST_CASE("a workspace folder lists Japanese names in UTF-8") {
  Library library;
  library.folder = library.root / kFolder;
  add_patch(library.folder / kFolder / kPatch);

  const auto repository = library.open();
  const auto entry = entry_at(repository, library.folder / kFolder / kPatch);
  const auto folder = from_path(kFolder);
  CHECK(library.workspace.folders().front().name == folder);
  CHECK(entry.name == from_path(kPatch.stem()));
  CHECK(entry.relative_path == folder + "/" + folder + "/" + from_path(kPatch));
  CHECK(repository.to_absolute_path(entry.relative_path) == entry.full_path);
}

TEST_CASE("a name with its marks apart is shown with them joined") {
  // "ga" in katakana, as macOS writes it in a file's name.
  const fs::path apart = u"\u30ab\u3099";
  const auto joined = from_path(u"\u30ac");
  Library library;
  library.folder = library.root / apart;
  add_patch(library.folder / apart / (apart.string() + ".dmp"));

  const auto repository = library.open();
  const auto entry =
      entry_at(repository, library.folder / apart / (apart.string() + ".dmp"));
  CHECK(entry.name == joined);
  CHECK(repository.tree().front().name == joined);
  const auto name = from_path(apart);
  CHECK(entry.relative_path == name + "/" + name + "/" + name + ".dmp");
  CHECK(repository.to_absolute_path(entry.relative_path) == entry.full_path);
}

TEST_CASE("the parse cache keeps Japanese names") {
  const TempDir root;
  const auto folder = root / kFolder;
  const auto package = folder / kPackage;
  const auto label = from_path(kFolder);
  fs::create_directories(folder);
  CHECK(formats::ginpkg::save_patch(package, make_patch(3)));

  patches::PersistentParseCache cache;
  cache.load(folder / "cache.json");
  patches::background_folder_scan::ScanProgress progress;
  patches::background_folder_scan::scan_and_warm(folder, label, &cache,
                                                 progress);
  CHECK(cache.dirty());
  CHECK(cache.save());

  patches::PersistentParseCache loaded;
  loaded.load(folder / "cache.json");
  const auto hit = loaded.lookup(package, fs::file_size(package),
                                 fs::last_write_time(package), label);
  CHECK(hit.has_value());
  CHECK(hit->full_path == package);
  CHECK(hit->relative_path == label + "/" + from_path(kPackage));
}

TEST_CASE("preferences keep Japanese folders") {
  const TempDir root;
  const auto folder = root / kFolder;
  fs::create_directories(folder);
  platform::PathService directories(folder / "config");
  const auto last_patch = from_path(kFolder) + "/" + from_path(kPatch);

  PreferenceManager preferences(directories);
  CHECK(preferences.add_workspace_folder(folder));
  preferences.set_last_save_directory(folder);
  preferences.set_last_patch_path(last_patch);
  CHECK(preferences.save_preferences());

  PreferenceManager loaded(directories);
  CHECK(loaded.workspace().paths() == std::vector<fs::path>{folder});
  CHECK(loaded.last_save_directory() == folder);
  CHECK(loaded.last_patch_path() == last_patch);

  const auto stored = read_json(directories.paths().preferences_file);
  CHECK(stored.at("workspace_folders").at(0) == from_path(folder));
}

} // namespace
