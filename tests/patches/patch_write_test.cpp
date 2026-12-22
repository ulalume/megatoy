// The rules that decide whether Save may write back to a file, and the
// writer that does it. Getting can_overwrite_in_place wrong is destructive
// in one direction (a bank overwritten by a single patch) and annoying in
// the other (a pointless Save As dialog), so the table is pinned here.

#include "formats/patch_loader.hpp"
#include "patches/patch_write.hpp"

#include "support/patches.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

TEST_CASE("only files of one writable patch are overwritten in place") {
  using patches::can_overwrite_in_place;

  // Single-patch writable formats: safe to overwrite.
  CHECK(can_overwrite_in_place("song.dmp"));
  CHECK(can_overwrite_in_place("song.fui"));
  CHECK(can_overwrite_in_place("song.tfi"));
  CHECK(can_overwrite_in_place("song.vgi"));
  CHECK(can_overwrite_in_place("song.eif"));
  CHECK(can_overwrite_in_place("SONG.DMP")); // case-insensitive

  // megatoy's container appends a version instead of replacing.
  CHECK(can_overwrite_in_place("song.ginpkg"));

  // Read only.
  CHECK(!can_overwrite_in_place("song.gin"));

  // Banks hold other instruments a single patch would destroy.
  CHECK(!can_overwrite_in_place("module.fur"));
  CHECK(!can_overwrite_in_place("module.dmf"));
  CHECK(!can_overwrite_in_place("bank.opm"));
  CHECK(!can_overwrite_in_place("song.mml"));

  // Read-only and unknown formats cannot be written at all.
  CHECK(!can_overwrite_in_place("preset.rym2612"));
  CHECK(!can_overwrite_in_place("song.vgm"));
  CHECK(!can_overwrite_in_place("song.vgz"));
  CHECK(!can_overwrite_in_place("file.wav"));
  CHECK(!can_overwrite_in_place("noextension"));
}

constexpr const char *kNames[] = {"out.dmp", "out.mml", "out.ginpkg"};

/// A folder with a file of algorithm 5 for each way of writing.
struct WrittenFiles : TempDir {
  WrittenFiles() {
    for (const auto *name : kNames) {
      CHECK(patches::write_patch(make_patch(5), *this / name));
    }
  }

  void check(const char *name) const {
    const auto loaded = formats::load_patch_from_file(*this / name);
    CHECK((loaded.status == formats::PatchLoadStatus::Success ||
           loaded.status == formats::PatchLoadStatus::MultiInstrument));
    CHECK(!loaded.patches.empty());
    CHECK(loaded.patches[0].instrument.algorithm == 5);
  }
};

TEST_CASE("a written patch loads back and leaves nothing beside it") {
  const WrittenFiles dir;
  for (const auto *name : kNames) {
    dir.check(name);
  }
  CHECK(std::distance(fs::directory_iterator(dir), fs::directory_iterator()) ==
        3);
}

TEST_CASE("a package is written at the path given") {
  const TempDir dir;
  CHECK(patches::write_patch(make_patch(5), dir / "twice.ginpkg.ginpkg"));
  CHECK(fs::exists(dir / "twice.ginpkg.ginpkg"));
  CHECK(!fs::exists(dir / "twice.ginpkg"));
}

TEST_CASE("a write that fails leaves the file as it was") {
  const WrittenFiles dir;
  for (const auto *name : kNames) {
    const auto path = dir / name;
    const auto size = fs::file_size(path);
    // A folder where the temporary file goes: it cannot be written.
    fs::create_directories(dir / ("." + std::string(name) + ".tmp") / "held");
    CHECK(!patches::write_patch(make_patch(2), path));
    CHECK(fs::file_size(path) == size);
    dir.check(name);
  }
}

const std::vector<formats::SaveFormatInfo> formats_offered{
    {".dmp", "DefleMask Preset", false},
    {".fui", "Furnace Instrument", false},
    {".mml", "MML", true},
    {".dmp", "DefleMask Preset", true}};

TEST_CASE("the save dialog offers every format once and the own one first") {
  const auto filters = patches::save_dialog_formats(formats_offered, ".fui");
  CHECK(filters.size() == 3);
  CHECK(filters[0].extension == ".fui");
  CHECK(filters[1].extension == ".dmp");
  CHECK(filters[2].display_name() == formats_offered[2].display_name());
}

TEST_CASE("the format is that of the name or else the one offered") {
  using patches::with_save_extension;
  CHECK(with_save_extension("lead.FUI", formats_offered, ".dmp") ==
        fs::path("lead.FUI"));
  CHECK(with_save_extension("lead", formats_offered, ".dmp") ==
        fs::path("lead.dmp"));
  CHECK(with_save_extension("lead.txt", formats_offered, ".dmp") ==
        fs::path("lead.txt.dmp"));
}

} // namespace
