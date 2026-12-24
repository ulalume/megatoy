#include "formats/ginpkg.hpp"
#include "formats/patch_io.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/persistent_parse_cache.hpp"
#include "ym2612/patch.hpp"

#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <chrono>
#include <filesystem>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

fs::file_time_type file_time(std::chrono::nanoseconds duration) {
  return fs::file_time_type(
      std::chrono::duration_cast<fs::file_time_type::duration>(duration));
}

patches::PatchEntry
sample_subtree(const fs::path &container_path,
               std::string relative_path = "library/bank.ginpkg") {
  patches::PatchEntry container;
  container.name = "bank";
  container.relative_path = std::move(relative_path);
  container.full_path = container_path;
  container.format = "ginpkg";
  container.is_directory = true;

  patches::PatchEntry child;
  child.name = "Bright Lead";
  child.relative_path = container.relative_path + "/version_abc";
  child.full_path = container_path;
  child.format = "ginpkg";
  child.is_directory = false;
  child.instrument_index = 7;
  child.source_relative_path = container.relative_path;
  child.container_item_id = "abc-123";
  patches::PatchMetadata metadata;
  metadata.star_rating = 5;
  child.metadata = metadata;
  container.children.push_back(std::move(child));
  return container;
}

void check_subtree(const patches::PatchEntry &actual,
                   const patches::PatchEntry &expected) {
  CHECK(actual.name == expected.name);
  CHECK(actual.relative_path == expected.relative_path);
  CHECK(actual.full_path == expected.full_path);
  CHECK(actual.format == expected.format);
  CHECK(actual.is_directory == expected.is_directory);
  CHECK(actual.instrument_index == expected.instrument_index);
  CHECK(actual.source_relative_path == expected.source_relative_path);
  CHECK(actual.container_item_id == expected.container_item_id);
  CHECK(actual.children.size() == expected.children.size());
  for (std::size_t index = 0; index < actual.children.size(); ++index) {
    check_subtree(actual.children[index], expected.children[index]);
  }
}

TEST_CASE("round trip and identity") {
  const TempDir root;
  const auto cache_path = root / "round-trip.json";
  const auto container_path = (root / "bank.ginpkg").lexically_normal();
  const auto modified = file_time(std::chrono::milliseconds(123456));
  const auto subtree = sample_subtree(container_path);

  patches::PersistentParseCache cache;
  cache.load(cache_path);
  CHECK(!cache.dirty());
  cache.store(container_path, 912, modified, "library", subtree);
  CHECK(cache.dirty());
  CHECK(cache.save());
  CHECK(!cache.dirty());

  patches::PersistentParseCache loaded;
  loaded.load(cache_path);
  auto hit = loaded.lookup(container_path, 912, modified, "library");
  CHECK(hit.has_value());
  check_subtree(*hit, subtree);
  CHECK(hit->children[0].instrument_index == 7);
  CHECK(hit->children[0].container_item_id == "abc-123");
  CHECK(!hit->children[0].metadata.has_value());

  CHECK(!loaded.lookup(container_path, 913, modified, "library").has_value());
  CHECK(!loaded
             .lookup(container_path, 912,
                     modified + std::chrono::milliseconds(2), "library")
             .has_value());
  CHECK(!loaded.lookup(container_path, 912, modified, "other").has_value());

  CHECK(loaded
            .lookup(container_path, 912,
                    modified + std::chrono::microseconds(999), "library")
            .has_value());
}

TEST_CASE("a path that is not UTF-8 leaves the others cached") {
  const TempDir root;
  const auto modified = file_time(std::chrono::milliseconds(42));
  patches::PersistentParseCache cache;
  cache.load(root / "cache.json");
  cache.store(root / "a.ginpkg", 1, modified, "library",
              sample_subtree(root / "a.ginpkg", "library/\xff.ginpkg"));
  cache.store(root / "b.ginpkg", 1, modified, "library",
              sample_subtree(root / "b.ginpkg"));
  CHECK(cache.save());

  patches::PersistentParseCache loaded;
  loaded.load(root / "cache.json");
  CHECK(loaded.lookup(root / "b.ginpkg", 1, modified, "library").has_value());
}

TEST_CASE("invalid files") {
  const TempDir root;
  const auto cache_path = root / "invalid.json";
  const auto container_path = root / "invalid.ginpkg";
  const auto modified = file_time(std::chrono::milliseconds(42));

  write_text(cache_path, "{not valid json");
  patches::PersistentParseCache corrupted;
  corrupted.load(cache_path);
  CHECK(!corrupted.lookup(container_path, 1, modified, "root").has_value());
  CHECK(!corrupted.dirty());

  patches::PersistentParseCache written;
  written.load(cache_path);
  written.store(container_path, 1, modified, "root",
                sample_subtree(container_path));
  CHECK(written.save());
  auto older = read_json(cache_path);
  older["version"] = 1;
  write_text(cache_path, older.dump());
  patches::PersistentParseCache wrong_version;
  wrong_version.load(cache_path);
  CHECK(!wrong_version.lookup(container_path, 1, modified, "root").has_value());
  CHECK(!wrong_version.dirty());
}

TEST_CASE("cap eviction") {
  const TempDir root;
  const auto cache_path = root / "cap.json";
  const auto modified = file_time(std::chrono::milliseconds(500));
  constexpr std::size_t extra_entries = 5;
  const auto entry_count =
      patches::PersistentParseCache::kMaxEntries + extra_entries;

  patches::PersistentParseCache cache;
  cache.load(cache_path);
  for (std::size_t index = 0; index < entry_count; ++index) {
    const auto path = root / ("container-" + std::to_string(index) + ".ginpkg");
    cache.store(path, index + 1, modified, "cap",
                sample_subtree(path, "cap/" + path.filename().string()));
  }
  CHECK(cache.save());

  patches::PersistentParseCache loaded;
  loaded.load(cache_path);
  for (std::size_t index = 0; index < entry_count; ++index) {
    const auto path = root / ("container-" + std::to_string(index) + ".ginpkg");
    const auto hit = loaded.lookup(path, index + 1, modified, "cap");
    CHECK(hit.has_value() == (index >= extra_entries));
  }
}

TEST_CASE("only a store leaves something to write") {
  const TempDir root;
  const auto cache_path = root / "used.json";
  const auto path = root / "bank.ginpkg";
  const auto modified = file_time(std::chrono::milliseconds(500));

  patches::PersistentParseCache cache;
  cache.load(cache_path);
  // One file in two workspace folders, one inside the other.
  cache.store(path, 1, modified, "outer", sample_subtree(path, "outer/bank"));
  cache.store(path, 1, modified, "inner", sample_subtree(path, "inner/bank"));
  CHECK(cache.save());

  cache.load(cache_path);
  for (const std::string label : {"outer", "inner"}) {
    const auto hit = cache.lookup(path, 1, modified, label);
    CHECK(hit.has_value());
    CHECK(hit->relative_path == label + "/bank");
  }
  CHECK(!cache.dirty());
}

ym2612::Patch integration_patch() {
  ym2612::Patch patch;
  patch.name = "Persistent integration";
  patch.instrument.algorithm = 4;
  patch.instrument.feedback = 6;
  return patch;
}

TEST_CASE("filesystem storage integration") {
  const TempDir root;
  const auto library = root / "integration-library";
  const auto cache_path = root / "integration-cache.json";
  const auto package = library / "cached.ginpkg";
  CHECK(formats::ginpkg::save_patch(package, integration_patch()));

  patches::PersistentParseCache first_cache;
  first_cache.load(cache_path);
  patches::FilesystemPatchStorage first_storage(
      library, "library", /*writable=*/true, &first_cache);
  std::vector<patches::PatchEntry> first_tree;
  first_storage.append_entries(first_tree);
  CHECK(first_storage.containers_parsed() == 1);
  CHECK(first_tree.size() == 1);
  CHECK(first_tree[0].children.size() == 1);
  CHECK(first_cache.save());

  patches::PersistentParseCache second_cache;
  second_cache.load(cache_path);
  patches::FilesystemPatchStorage second_storage(
      library, "library", /*writable=*/true, &second_cache);
  std::vector<patches::PatchEntry> second_tree;
  second_storage.append_entries(second_tree);
  CHECK(second_storage.containers_parsed() == 0);
  CHECK(second_tree.size() == first_tree.size());
  check_subtree(second_tree[0], first_tree[0]);
}

TEST_CASE("a bank with a name that is not utf-8 is listed and kept") {
  const TempDir root;
  const auto library = root / "library";
  fs::create_directories(library);
  auto patch = integration_patch();
  patch.name = "\x83\x73\x83\x41"; // Shift JIS
  CHECK(formats::write_patch(patch, library / "bank.mml"));
  patch.name = "F\xfcr";
  CHECK(formats::write_patch(patch, library / "other.mml"));

  patches::PersistentParseCache cache;
  cache.load(root / "cache.json");
  const patches::FilesystemPatchStorage storage(library, "library",
                                                /*writable=*/true, &cache);
  std::vector<patches::PatchEntry> tree;
  storage.append_entries(tree);
  CHECK(cache.save());
  CHECK(tree[0].children.at(0).children.at(0).name == "\u30d4\u30a2");
  CHECK(tree[0].children.at(1).children.at(0).name == "F\uFFFDr");
}

} // namespace

