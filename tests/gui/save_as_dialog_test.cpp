#include "gui/save_as_dialog.hpp"
#include "patches/filename_utils.hpp"
#include "support/test.hpp"

#include <filesystem>

namespace fs = std::filesystem;

namespace {

std::vector<formats::SaveFormatInfo> formats() {
  return {
      {".gin", "megatoy"}, {".dmp", "DefleMask"}, {".vgi", "VGM Music Maker"}};
}

TEST_CASE("a writable extension is kept") {
  CHECK(ui::default_save_as_extension(".gin", formats()) == ".gin");
  CHECK(ui::default_save_as_extension(".vgi", formats()) == ".vgi");
}

TEST_CASE("anything else falls back") {
  // Read-only formats and a patch with no file of its own alike.
  CHECK(ui::default_save_as_extension(".opm", formats()) == ".dmp");
  CHECK(ui::default_save_as_extension("", formats()) == ".dmp");
  CHECK(ui::default_save_as_extension(".gin", {}) == ".dmp");
}

TEST_CASE("the patch folder wins when it is writable") {
  CHECK(ui::default_save_as_folder(fs::path("/patches/mine"),
                                   fs::path("/patches/default")) ==
        fs::path("/patches/mine"));
}

TEST_CASE("a read only source falls back to the default folder") {
  CHECK(
      ui::default_save_as_folder(std::nullopt, fs::path("/patches/default")) ==
      fs::path("/patches/default"));
}

TEST_CASE("the target is the folder the name and the format") {
  CHECK(ui::save_as_target_path(fs::path("/patches/mine"), "Lead", ".dmp") ==
        fs::path("/patches/mine/Lead.dmp"));
  CHECK(ui::save_as_target_path(fs::path("/patches/mine"), "Bass", ".gin") ==
        fs::path("/patches/mine/Bass.gin"));
}

TEST_CASE("a name the storage would change is changed here too") {
  CHECK(ui::save_as_target_path(fs::path("/patches/mine"), "", ".gin") ==
        fs::path("/patches/mine/patch.gin"));
  CHECK(ui::save_as_target_path(fs::path("/patches/mine"), "a/b", ".gin") ==
        fs::path("/patches/mine") /
            (patches::sanitize_filename("a/b") + ".gin"));
}

TEST_CASE("a copy is named after what it copies") {
  CHECK(ui::duplicate_stem("init") == "init copy");
  CHECK(ui::duplicate_stem("Lead 2") == "Lead 2 copy");
  // Nothing to name it after: the same fallback the target path uses.
  CHECK(ui::duplicate_stem("") == "patch copy");
}

TEST_CASE("the dialog opens on a folder it offers") {
  const std::vector<megatoy::workspace::Folder> choices{
      {fs::path("/patches/first"), "first"},
      {fs::path("/patches/last"), "last"}};
  CHECK(ui::save_as_initial_folder(choices, fs::path("/patches/last")) ==
        fs::path("/patches/last"));
  CHECK(ui::save_as_initial_folder(choices, fs::path("/patches/elsewhere")) ==
        fs::path("/patches/first"));
  CHECK(ui::save_as_initial_folder({}, fs::path("/patches/first")).empty());
}

TEST_CASE("the folder row appears only when there is a choice") {
  const std::vector<megatoy::workspace::Folder> one{
      {fs::path("/patches/only"), "only"}};
  const std::vector<megatoy::workspace::Folder> two{
      {fs::path("/patches/first"), "first"},
      {fs::path("/patches/last"), "last"}};
  CHECK(!ui::save_as_shows_folder_choice({}));
  CHECK(!ui::save_as_shows_folder_choice(one));
  CHECK(ui::save_as_shows_folder_choice(two));
}

TEST_CASE("only writable folders are offered in order") {
  const std::vector<megatoy::workspace::Folder> folders{
      {fs::path("/patches/first"), "first", true, true},
      {fs::path("/patches/locked"), "locked", true, false},
      {fs::path("/patches/last"), "last", true, true}};
  const auto choices = ui::save_as_folder_choices(folders);
  CHECK(choices.size() == 2);
  CHECK(choices[0].path == fs::path("/patches/first"));
  CHECK(choices[1].path == fs::path("/patches/last"));
}

} // namespace

