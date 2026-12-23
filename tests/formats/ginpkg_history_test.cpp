// The version history inside a .ginpkg: saving over a package archives the
// previous current patch, and versions can be read back. This is the
// mechanism behind Save Version and the package entries in the patch tree.

#include "formats/ginpkg.hpp"

#include "support/package.hpp"
#include "support/patches.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace {

struct Package {
  TempDir dir;
  std::filesystem::path path = dir / "pkg.ginpkg";

  void save(const std::string &name, int algorithm) {
    auto patch = make_patch(algorithm);
    patch.name = name;
    CHECK(formats::ginpkg::save_patch(path, patch));
  }

  auto history() const {
    const auto package = formats::ginpkg::load_package(path);
    CHECK(package.has_value());
    return package->versions;
  }
};

TEST_CASE("the first save makes a package without history") {
  Package package;
  package.save("first", 1);
  CHECK(package.history().empty());
}

TEST_CASE("saving again archives the patch before") {
  Package package;
  package.save("first", 1);
  package.save("second", 2);
  const auto history = package.history();
  CHECK(history.size() == 1);
  CHECK(!history[0].uuid.empty());

  const auto archived =
      formats::ginpkg::load_patch(package.path, history[0].uuid);
  CHECK(archived.has_value());
  CHECK(archived->name == "first");
  CHECK(archived->instrument.algorithm == 1);

  // And the package's current patch is the newer one.
  const auto loaded = formats::ginpkg::load_patch(package.path);
  CHECK(loaded.has_value());
  CHECK(loaded->name == "second");
  CHECK(loaded->instrument.algorithm == 2);

  package.save("third", 3);
  CHECK(package.history().size() == 2);
}

TEST_CASE("versions missing from the history are kept") {
  Package package;
  package.save("first", 1);
  package.save("second", 2);
  package.save("third", 3);
  const auto before = package.history();
  CHECK(before.size() == 2);

  std::optional<std::string> history;
  std::vector<std::string> names{"first", "second", "third"};
  DOCTEST_SUBCASE("no history") {}
  DOCTEST_SUBCASE("not JSON") { history = "{\"versions\": [{\"uu"; }
  DOCTEST_SUBCASE("no versions") { history = "{}"; }
  DOCTEST_SUBCASE("one version") {
    history = "{\"versions\": [{\"uuid\": \"" + before[1].uuid +
              "\", \"timestamp\": \"2026-12-23T00:00:00Z\"}]}";
  }
  DOCTEST_SUBCASE("versions without their time, in another order") {
    history = "{\"versions\": [{\"uuid\": \"" + before[1].uuid +
              "\"}, {\"uuid\": \"" + before[0].uuid + "\"}]}";
    names = {"second", "first", "third"};
  }
  auto files = read_package_files(package.path);
  std::erase_if(files,
                [](const auto &file) { return file.first == "history.json"; });
  if (history) {
    files.emplace_back("history.json", *history);
  }
  files.emplace_back("__MACOSX/._current.gin", "not a version");
  write_package_files(package.path, files);

  package.save("fourth", 4);
  const auto after = package.history();
  CHECK(after.size() == 3);
  for (std::size_t index = 0; index < after.size(); ++index) {
    const auto patch =
        formats::ginpkg::load_patch(package.path, after[index].uuid);
    CHECK(patch.has_value());
    CHECK(patch->name == names[index]);
  }
}

} // namespace
