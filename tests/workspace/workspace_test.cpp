#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "workspace/path_policy.hpp"
#include "workspace/workspace.hpp"

#include <filesystem>

namespace fs = std::filesystem;

namespace {

/// The folders "alpha", with "nested" in it, and "beta".
struct Folders : TempDir {
  Folders() {
    fs::create_directories(*this / "alpha" / "nested");
    fs::create_directories(*this / "beta");
  }
};

TEST_CASE("add remove and dedupe") {
  const Folders root;
  megatoy::workspace::Workspace workspace;
  CHECK(workspace.empty());

  CHECK(workspace.add(root / "alpha"));
  CHECK(workspace.add(root / "beta"));
  CHECK(workspace.folders().size() == 2);

  // The same folder reached by a different route is still the same folder.
  CHECK(!workspace.add(root / "alpha"));
  CHECK(!workspace.add(root / "alpha" / "nested" / ".."));
  CHECK(workspace.folders().size() == 2);

  // A file, or something that does not exist, is not a folder.
  CHECK(!workspace.add(root / "does_not_exist"));

  CHECK(workspace.remove(root / "alpha"));
  CHECK(!workspace.remove(root / "alpha"));
  CHECK(workspace.folders().size() == 1);
  CHECK(workspace.folders()[0].name == "beta");
}

TEST_CASE("order and default save folder") {
  const Folders root;
  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(root / "alpha"));
  CHECK(workspace.add(root / "beta"));

  // New patches go to the first writable folder.
  CHECK(workspace.default_save_folder() == root / "alpha");

  CHECK(workspace.reorder(1, 0));
  CHECK(workspace.folders()[0].name == "beta");
  CHECK(workspace.default_save_folder() == root / "beta");

  CHECK(!workspace.reorder(0, 0));
  CHECK(!workspace.reorder(0, 5));
}

// A folder on an unplugged drive must not silently vanish from the list.
TEST_CASE("missing folder is kept") {
  const Folders root;
  const auto temporary = root / "removable";
  fs::create_directories(temporary);

  megatoy::workspace::Workspace workspace;
  workspace.set_paths({root / "alpha", temporary});
  CHECK(workspace.folders().size() == 2);
  CHECK(workspace.folders()[1].available);

  fs::remove_all(temporary);
  workspace.refresh();
  CHECK(workspace.folders().size() == 2);
  CHECK(!workspace.folders()[1].available);
  CHECK(!workspace.folders()[1].writable);
  // A missing folder cannot be the save target.
  CHECK(workspace.default_save_folder() == root / "alpha");

  // Round-tripping through preferences keeps it too.
  megatoy::workspace::Workspace reloaded;
  reloaded.set_paths(workspace.paths());
  CHECK(reloaded.folders().size() == 2);
}

TEST_CASE("refresh recovers folder availability") {
  const Folders root;
  const auto removable = root / "refresh-removable";
  fs::create_directories(removable);

  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(removable));
  CHECK(workspace.folders()[0].available);
  const auto after_add = workspace.revision();

  fs::remove_all(removable);
  CHECK(workspace.refresh());
  CHECK(!workspace.folders()[0].available);
  CHECK(!workspace.folders()[0].writable);
  CHECK(workspace.revision() > after_add);

  const auto after_removal = workspace.revision();
  CHECK(!workspace.refresh());
  CHECK(workspace.revision() == after_removal);

  fs::create_directories(removable);
  CHECK(workspace.refresh());
  CHECK(workspace.folders()[0].available);
  CHECK(workspace.folders()[0].writable);
  CHECK(workspace.revision() > after_removal);
}

TEST_CASE("owner lookup") {
  const Folders root;
  // Saved before nesting was turned away, a list can still hold both.
  megatoy::workspace::Workspace workspace;
  workspace.set_paths({root / "alpha", root / "alpha" / "nested"});
  CHECK(workspace.folders().size() == 2);

  // The deepest match wins.
  const auto *owner = workspace.owner_of(root / "alpha" / "nested" / "x.dmp");
  CHECK(owner != nullptr);
  CHECK(owner->path == root / "alpha" / "nested");

  const auto *shallow = workspace.owner_of(root / "alpha" / "y.dmp");
  CHECK(shallow != nullptr);
  CHECK(shallow->path == root / "alpha");

  CHECK(workspace.owner_of(root / "beta" / "z.dmp") == nullptr);
}

TEST_CASE("nesting is seen both ways") {
  const Folders root;
  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(root / "alpha"));

  // A folder inside one in the list is turned away.
  CHECK(!workspace.add(root / "alpha" / "nested"));
  const auto *outer = workspace.enclosing(root / "alpha" / "nested");
  CHECK(outer != nullptr);
  CHECK(outer->path == root / "alpha");
  CHECK(workspace.enclosing(root / "alpha") == nullptr);
  CHECK(workspace.enclosing(root / "alphabet") == nullptr);

  // One holding a folder in the list is let in beside it, and reports it.
  const auto inside = workspace.enclosed_by(root);
  CHECK(inside.size() == 1);
  CHECK(inside.front()->path == root / "alpha");
  CHECK(workspace.add(root));
  CHECK(workspace.enclosing(root / "alpha")->path == root);
  CHECK(workspace.enclosed_by(root / "alpha").empty());
}

TEST_CASE("revision tracks changes") {
  const Folders root;
  megatoy::workspace::Workspace workspace;
  const auto initial = workspace.revision();
  CHECK(workspace.add(root / "alpha"));
  CHECK(workspace.revision() != initial);

  const auto after_add = workspace.revision();
  CHECK(!workspace.add(root / "alpha"));
  // A rejected add must not make observers rebuild for nothing.
  CHECK(workspace.revision() == after_add);
}

TEST_CASE("path comparison policy") {
  const Folders root;
  const auto alpha = root / "alpha";
  CHECK(megatoy::workspace::paths_equal(alpha, alpha.string() + "/"));
  CHECK(megatoy::workspace::paths_equal(alpha, alpha / "nested" / ".."));
  CHECK(!megatoy::workspace::paths_equal(alpha, root / "beta"));
}

TEST_CASE("workspace rename keeps position and refuses collisions") {
  const TempDir root;
  const auto first = root / "one";
  const auto second = root / "two";
  const auto third = root / "three";
  fs::create_directories(first);
  fs::create_directories(second);
  fs::create_directories(third);

  megatoy::workspace::Workspace workspace;
  CHECK(workspace.add(first));
  CHECK(workspace.add(second));
  CHECK(workspace.add(third));
  const auto revision = workspace.revision();

  const auto *stored = workspace.find(second);
  CHECK(stored != nullptr);
  const auto stored_path = stored->path;

  // Onto a path another folder already occupies: refused, nothing moves.
  CHECK(!workspace.rename(stored_path, third));
  CHECK(workspace.revision() == revision);

  const auto renamed = root / "second";
  fs::rename(second, renamed);
  CHECK(workspace.rename(stored_path, renamed));
  CHECK(workspace.revision() != revision);

  const auto &folders = workspace.folders();
  CHECK(folders.size() == 3);
  CHECK(folders[1].name == "second");
  CHECK(workspace.contains(renamed));
  CHECK(workspace.contains(first));
  CHECK(workspace.contains(third));

  // A path nobody registered is not renamed into the list.
  CHECK(!workspace.rename(root / "never-added", root / "nope"));
}

TEST_CASE("same named folders are told apart") {
  const Folders root;
  using megatoy::workspace::Workspace;
  const auto first = root / "names" / "songs" / "patches";
  const auto second = root / "names" / "home" / "desk" / "patches";
  const auto third = root / "names" / "other" / "songs" / "patches";
  const auto alone = root / "names" / "bank";
  for (const auto &path : {first, second, third, alone}) {
    fs::create_directories(path);
  }
  Workspace workspace;
  CHECK(workspace.add(first));
  CHECK(workspace.add(alone));
  CHECK(workspace.telling_parents(*workspace.find(first)).empty());
  CHECK(workspace.display_name(*workspace.find(first)) == "patches");
  CHECK(workspace.add(second));
  CHECK(workspace.display_name(*workspace.find(alone)) == "bank");
  CHECK(workspace.telling_parents(*workspace.find(first)) == "songs/");
  CHECK(workspace.telling_parents(*workspace.find(second)) == "desk/");
  CHECK(workspace.display_name(*workspace.find(second)) == "desk/patches");
  // The folder above is the same for these, so the next one up is shown.
  CHECK(workspace.add(third));
  CHECK(workspace.telling_parents(*workspace.find(first)) == "names/songs/");
  CHECK(workspace.telling_parents(*workspace.find(third)) == "other/songs/");
  CHECK(workspace.telling_parents(*workspace.find(second)) == "desk/");
}

} // namespace
