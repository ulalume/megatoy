#include "patches/patch_metadata.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

TEST_CASE("sidecar paths") {
  CHECK(patches::sidecar::path_for("/lib/bass/sub.dmp") ==
        fs::path("/lib/bass/.ym2612/sub.dmp.json"));
  CHECK(patches::sidecar::path_for("/lib/bank.opm", "0_piano") ==
        fs::path("/lib/.ym2612/bank.opm/0_piano.json"));
}

TEST_CASE("round trip keeps unknown fields") {
  Library library;
  const auto &folder = library.folder;
  const auto patch = folder / "bass" / "sub bass.dmp";
  add_patch(patch);
  const auto sidecar = folder / "bass" / ".ym2612" / "sub bass.dmp.json";
  write_text(sidecar, R"({"icon": "synth-bass", "gm": [39], "role": "bass",
    "timbre": ["dark"]})");

  auto repository = library.open();
  const auto entry = entry_at(repository, patch);
  CHECK(entry.metadata);
  CHECK(entry.metadata->icon == "synth-bass");
  CHECK(entry.metadata->extra["role"] == "bass");

  auto metadata = *entry.metadata;
  metadata.star_rating = 3;
  CHECK(repository.update_patch_metadata(entry.relative_path, metadata));

  const auto text = read_text(sidecar);
  const auto written = nlohmann::json::parse(text);
  CHECK(text == written.dump(2) + "\n");
  CHECK(written["star_rating"] == 3);
  CHECK(written["icon"] == "synth-bass");
  CHECK(written["gm"] == nlohmann::json::array({39}));
  CHECK(written["role"] == "bass");
  CHECK(written["timbre"] == nlohmann::json::array({"dark"}));
  CHECK(written["created_at"].is_string());
  CHECK(written["updated_at"].is_string());
}

TEST_CASE("a listed folder has every sidecar the file system finds") {
  Library library;
  const auto &folder = library.folder;
  // "ga" in katakana and an accented e, joined and apart.
  const std::vector<fs::path> patches = {
      u"plain.dmp",  u"Upper.dmp",  u"none.dmp",       u"a.b.dmp",
      u"\u30ac.dmp", u"\u30ad.dmp", u"\u00c9tude.dmp", u"bank.opm"};
  const std::vector<fs::path> sidecars = {
      u"plain.dmp.json",        u"upper.DMP.json",       u"a.b.dmp.json",
      u"\u30ab\u3099.dmp.json", u"e\u0301TUDE.dmp.json", u"gone.dmp.json",
      u"bank.opm.json"};
  for (const auto &patch : patches) {
    write_text(folder / patch, "");
  }
  for (const auto &sidecar : sidecars) {
    write_text(folder / ".ym2612" / sidecar, "{}");
  }
  write_text(folder / ".ym2612" / "bank.opm" / "0_a.json", "{}");

  const patches::sidecar::Listing listing(folder);
  for (const auto &patch : patches) {
    if (fs::exists(patches::sidecar::path_for(folder / patch))) {
      CHECK(listing.may_have(folder / patch, {}));
    }
  }
  CHECK(listing.may_have(folder / "bank.opm", "0_a"));
  CHECK(!listing.may_have(folder / "none.dmp", {}));
  CHECK(!listing.may_have(folder / "plain.dmp", "0_a"));
  // One that cannot be read tells nothing.
  CHECK(patches::sidecar::Listing(folder / "gone")
            .may_have(folder / "plain.dmp", {}));
}

TEST_CASE("wrong types are ignored and kept") {
  Library library;
  const auto &folder = library.folder;
  const auto patch = folder / "lead.dmp";
  add_patch(patch);
  const auto sidecar = folder / ".ym2612" / "lead.dmp.json";
  write_text(
      sidecar,
      R"({"icon": 5, "star_rating": 9, "tags": ["a", 1], "notes": "n"})");

  auto repository = library.open();
  const auto entry = entry_at(repository, patch);
  CHECK(entry.metadata);
  CHECK(entry.metadata->icon.empty());
  CHECK(entry.metadata->star_rating == 0);
  CHECK(entry.metadata->tags.empty());
  CHECK(entry.metadata->notes == "n");

  auto metadata = *entry.metadata;
  metadata.icon = "organ";
  CHECK(repository.update_patch_metadata(entry.relative_path, metadata));
  const auto written = read_json(sidecar);
  CHECK(written["icon"] == "organ");
  CHECK(written["star_rating"] == 9);
  CHECK(written["tags"] == nlohmann::json::parse(R"(["a", 1])"));
  CHECK(written["notes"] == "n");
}

TEST_CASE("unreadable sidecar affects one patch") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "a.dmp");
  add_patch(folder / "b.dmp");
  const auto broken = folder / ".ym2612" / "a.dmp.json";
  write_text(broken, "{not json");
  write_text(folder / ".ym2612" / "b.dmp.json", R"({"icon": "bell"})");

  auto repository = library.open();
  const auto a = entry_at(repository, folder / "a.dmp");
  const auto b = entry_at(repository, folder / "b.dmp");
  CHECK(!a.metadata);
  CHECK(b.metadata);
  CHECK(b.metadata->icon == "bell");

  // Not written over: the file may be someone's to fix.
  CHECK(!repository.update_patch_metadata(a.relative_path, {.star_rating = 2}));
  CHECK(read_text(broken) == "{not json");
}

TEST_CASE("empty entry removes file") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "a.dmp");

  auto repository = library.open();
  const auto relative = relative_of(repository, folder / "a.dmp");

  CHECK(repository.update_patch_metadata(relative,
                                         {.hash = "abc", .star_rating = 4}));
  CHECK(fs::exists(folder / ".ym2612" / "a.dmp.json"));

  // A hash and timestamps alone are not worth a file.
  CHECK(repository.update_patch_metadata(relative, {.hash = "abc"}));
  CHECK(!fs::exists(folder / ".ym2612" / "a.dmp.json"));
  CHECK(!fs::exists(folder / ".ym2612"));
}

TEST_CASE("migration") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "a.dmp");
  add_patch(folder / "sub" / "b.dmp");
  write_text(folder / ".megatoy" / "patches.json", R"({
  "patches": {
    "a.dmp": {"star_rating": 2, "icon": "old", "category": "Lead"},
    "gone.dmp": {"star_rating": 5}
  },
  "version": 1
})");
  write_text(folder / ".ym2612" / "patches.json", R"({
  "patches": {
    "a.dmp": {"icon": "organ"},
    "sub/b.dmp": {"star_rating": 3, "role": "bass"}
  },
  "version": 1
})");
  write_text(folder / "sub" / ".ym2612" / "b.dmp.json",
             R"({"star_rating": 1})");

  auto repository = library.open();

  const auto a = read_json(folder / ".ym2612" / "a.dmp.json");
  CHECK(a["icon"] == "organ");
  CHECK(a["star_rating"] == 2);
  CHECK(!a.contains("category"));
  const auto b = read_json(folder / "sub" / ".ym2612" / "b.dmp.json");
  CHECK(b["star_rating"] == 1);
  CHECK(b["role"] == "bass");
  CHECK(!fs::exists(folder / ".ym2612" / "gone.dmp.json"));
  CHECK(!fs::exists(folder / ".ym2612" / "patches.json"));
  CHECK(!fs::exists(folder / ".megatoy"));

  const auto entry = entry_at(repository, folder / "a.dmp");
  CHECK(entry.metadata);
  CHECK(entry.metadata->icon == "organ");
}

TEST_CASE("unreadable legacy file is left") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "a.dmp");
  const auto legacy = folder / ".ym2612" / "patches.json";
  write_text(legacy, "{broken");
  write_text(folder / ".ym2612" / "a.dmp.json", R"({"icon": "bass"})");

  auto repository = library.open();

  CHECK(read_text(legacy) == "{broken");
  const auto entry = entry_at(repository, folder / "a.dmp");
  CHECK(entry.metadata);
  CHECK(entry.metadata->icon == "bass");
}

TEST_CASE("builtin base layer") {
  Library library;
  auto &[root, folder, workspace] = library;
  const auto builtin = root / "builtin";
  const auto preset = builtin / "keys" / "piano.dmp";
  add_patch(preset);
  const auto bundled = builtin / "keys" / ".ym2612" / "piano.dmp.json";
  const std::string bundled_text =
      R"({"icon": "grand-piano", "role": "keys", "star_rating": 2})";
  write_text(bundled, bundled_text);
  const auto stored = root / "config" / "builtin_presets.json";
  // One the bundle has no metadata for.
  const auto plain = builtin / "plain.dmp";
  add_patch(plain);

  const auto entry_in = [&](const patches::PatchRepository &repository) {
    const auto entry = entry_at(repository, preset);
    CHECK(entry.metadata);
    return entry;
  };
  const auto stored_entry = [&]() {
    const auto patches = read_json(stored)["patches"];
    return patches.contains("keys/piano.dmp") ? patches["keys/piano.dmp"]
                                              : nlohmann::json();
  };

  {
    patches::PatchRepository repository(workspace, builtin, stored);
    auto entry = entry_in(repository);
    CHECK(entry.metadata->icon == "grand-piano");
    CHECK(entry.metadata->star_rating == 2);
    CHECK(repository.can_edit_metadata(entry));
    CHECK(!repository.can_delete_patch(entry));
    CHECK(!fs::exists(stored));

    auto metadata = *entry.metadata;
    metadata.star_rating = 5;
    CHECK(repository.update_patch_metadata(entry.relative_path, metadata));
    const auto own = stored_entry();
    CHECK(own["star_rating"] == 5);
    CHECK(!own.contains("icon"));
    CHECK(!own.contains("role"));

    repository.refresh();
    entry = entry_in(repository);
    metadata = *entry.metadata;
    metadata.icon.clear();
    CHECK(repository.update_patch_metadata(entry.relative_path, metadata));
    CHECK(stored_entry()["icon"] == "");

    CHECK(repository.update_patch_metadata(relative_of(repository, plain),
                                           {.star_rating = 4, .icon = "bass"}));
    CHECK(!fs::exists(builtin / ".ym2612"));
  }

  // Presets that are missing for once lose nothing.
  patches::PatchRepository(workspace, root / "no_presets", stored);

  {
    patches::PatchRepository repository(workspace, builtin, stored);
    const auto entry = entry_in(repository);
    CHECK(entry.metadata->star_rating == 5);
    CHECK(entry.metadata->icon.empty());
    CHECK(entry.metadata->extra["role"] == "keys");
    const auto rated = entry_at(repository, plain).metadata;
    CHECK(rated);
    CHECK(rated->star_rating == 4);
    CHECK(rated->icon == "bass");

    // Back to the bundle's values: nothing of the user's is left.
    auto metadata = *entry.metadata;
    metadata.icon = "grand-piano";
    metadata.star_rating = 2;
    CHECK(repository.update_patch_metadata(entry.relative_path, metadata));
    CHECK(stored_entry().is_null());
  }
  CHECK(read_text(bundled) == bundled_text);
}

TEST_CASE("copy takes metadata without bookkeeping") {
  Library library;
  const auto &folder = library.folder;
  add_patch(folder / "a.dmp");
  write_text(folder / ".ym2612" / "a.dmp.json",
             R"({"icon": "bell", "role": "keys", "hash": "abc",
                 "created_at": "2020-01-01T00:00:00Z"})");

  auto repository = library.open();
  const auto metadata = entry_at(repository, folder / "a.dmp").metadata;

  add_patch(folder / "b.dmp");
  repository.copy_patch_metadata(metadata, folder / "b.dmp");
  const auto copied = read_json(folder / ".ym2612" / "b.dmp.json");
  CHECK(copied["icon"] == "bell");
  CHECK(copied["role"] == "keys");
  CHECK(!copied.contains("hash"));
  CHECK(copied["created_at"] != "2020-01-01T00:00:00Z");

  // A copy of a patch with nothing recorded has nothing either.
  repository.copy_patch_metadata(nullptr, folder / "b.dmp");
  CHECK(!fs::exists(folder / ".ym2612" / "b.dmp.json"));

  // In a bank or package the metadata is that of the patch it lists.
  for (const std::string name : {"c.mml", "d.ginpkg"}) {
    ym2612::Patch patch;
    patch.name = "lead/pad";
    CHECK(formats::write_patch(patch, folder / name));
    repository.copy_patch_metadata(metadata, folder / name);
    repository.refresh();
    const auto container = entry_at(repository, folder / name);
    CHECK(container.children.size() == 1);
    const auto &listed = container.children.front();
    CHECK(listed.metadata);
    CHECK(listed.metadata->icon == "bell");
    CHECK(!fs::exists(folder / ".ym2612" / (name + ".json")));
  }
}

} // namespace

