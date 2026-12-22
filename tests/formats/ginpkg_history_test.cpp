// The version history inside a .ginpkg: saving over a package archives the
// previous current patch, and versions can be read back. This is the
// mechanism behind Save Version and the package entries in the patch tree.

#include "formats/ginpkg.hpp"

#include "support/patches.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <filesystem>
#include <string>

namespace {

struct Package {
  TempDir dir;
  std::filesystem::path path;

  void save(const std::string &name, int algorithm) {
    auto patch = make_patch(algorithm);
    patch.name = name;
    const auto saved = formats::ginpkg::save_patch(dir, patch, "pkg");
    CHECK(saved.has_value());
    path = *saved;
  }

  auto history() const {
    const auto package = formats::ginpkg::load_package(path);
    CHECK(package.has_value());
    return package->history();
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
      formats::ginpkg::read_version(package.path, history[0].uuid);
  CHECK(archived.has_value());
  CHECK(archived->name == "first");
  CHECK(archived->instrument.algorithm == 1);

  // And the package's current patch is the newer one.
  const auto loaded = formats::ginpkg::read_file(package.path);
  CHECK(loaded.size() == 1);
  CHECK(loaded[0].name == "second");
  CHECK(loaded[0].instrument.algorithm == 2);

  package.save("third", 3);
  CHECK(package.history().size() == 2);
}

} // namespace
