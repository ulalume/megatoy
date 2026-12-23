#include "formats/ginpkg.hpp"
#include "formats/ym2612_format_adapter.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/import_pipeline.hpp"
#include "patches/patch_repository.hpp"
#include "ym2612/patch.hpp"

#include "support/files.hpp"
#include "support/package.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "support/vgm.hpp"
#include <algorithm>
#include <filesystem>
#include <miniz.h>
#include <string>
#include <vector>
#include <ym2612_format/converter.hpp>

namespace {

namespace fs = std::filesystem;
namespace pipeline = patches::import_pipeline;

ym2612::Patch sample_patch() {
  ym2612::Patch patch;
  patch.name = "Import validation";
  patch.instrument.algorithm = 3;
  patch.instrument.feedback = 5;
  for (std::size_t index = 0; index < 4; ++index) {
    auto &op = patch.instrument.operators[index];
    op.attack_rate = static_cast<std::uint8_t>(20 + index);
    op.decay_rate = static_cast<std::uint8_t>(8 + index);
    op.sustain_rate = static_cast<std::uint8_t>(4 + index);
    op.release_rate = static_cast<std::uint8_t>(3 + index);
    op.sustain_level = static_cast<std::uint8_t>(5 + index);
    op.total_level = static_cast<std::uint8_t>(16 + index);
    op.multiple = static_cast<std::uint8_t>(index + 1);
  }
  return patch;
}

void put_u32(std::vector<std::uint8_t> &bytes, std::size_t offset,
             std::uint32_t value) {
  bytes[offset] = static_cast<std::uint8_t>(value);
  bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
  bytes[offset + 2] = static_cast<std::uint8_t>(value >> 16);
  bytes[offset + 3] = static_cast<std::uint8_t>(value >> 24);
}

void append_u32(std::vector<std::uint8_t> &bytes, std::uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    bytes.push_back(static_cast<std::uint8_t>(value >> shift));
  }
}

std::vector<std::uint8_t> make_dmf() {
  const char magic[] = ".DelekDefleMask.";
  std::vector<std::uint8_t> raw(magic, magic + 16);
  raw.push_back(0x18); // version
  raw.push_back(0x02); // Genesis
  raw.insert(raw.end(), {0, 0, 4, 16, 0, 0, 0, 0, 0, 0, 0, 0});
  append_u32(raw, 64); // rows per pattern
  raw.push_back(0);    // no pattern-matrix rows
  raw.push_back(1);    // one instrument
  raw.insert(raw.end(), {4, 'T', 'e', 's', 't', 1});
  raw.insert(raw.end(), {3, 5, 0, 0}); // alg/fb/fms/ams
  for (int op = 0; op < 4; ++op) {
    raw.insert(raw.end(), {0, 31, 8, 1, 5, 4, 20, 0, 0, 3, 4, 0});
  }
  mz_ulong compressed_size = mz_compressBound(raw.size());
  std::vector<std::uint8_t> compressed(compressed_size);
  CHECK(mz_compress2(compressed.data(), &compressed_size, raw.data(),
                     raw.size(), MZ_BEST_SPEED) == MZ_OK);
  compressed.resize(compressed_size);
  return compressed;
}

std::vector<std::uint8_t> make_fur(const ym2612::Patch &patch) {
  const auto fui =
      formats::adapter::serialize(ym2612_format::Format::Fui, patch);
  CHECK(fui.has_value());
  CHECK(fui->size() > 8);
  const char magic[] = "-Furnace module-";
  std::vector<std::uint8_t> bytes(magic, magic + 16);
  bytes.resize(32, 0);
  bytes[16] = 240;
  put_u32(bytes, 20, 32);
  bytes.insert(bytes.end(), {'I', 'N', 'F', '2'});
  append_u32(bytes, 0);
  bytes.insert(bytes.end(), 8, 0);         // eight empty metadata strings
  append_u32(bytes, 0);                    // tuning float
  bytes.push_back(0);                      // automatic system name
  append_u32(bytes, 0);                    // master-volume float
  bytes.insert(bytes.end(), {0, 0, 0, 0}); // channels/chips
  append_u32(bytes, 0);                    // patchbay count
  bytes.push_back(0);                      // automatic patchbay
  bytes.push_back(0x04);                   // instrument element list
  append_u32(bytes, 1);
  const auto pointer_offset = bytes.size();
  append_u32(bytes, 0);
  bytes.push_back(0); // element-list terminator
  put_u32(bytes, pointer_offset, static_cast<std::uint32_t>(bytes.size()));
  bytes.insert(bytes.end(), {'I', 'N', 'S', '2'});
  append_u32(bytes, static_cast<std::uint32_t>(fui->size() - 4));
  bytes.insert(bytes.end(), fui->begin() + 4, fui->end());
  return bytes;
}

std::vector<std::uint8_t> bytes_of(const std::string &text) {
  return {text.begin(), text.end()};
}

/// Expects the pipeline to take a file of these bytes.
void check_accepted(const std::string &name,
                    const std::vector<std::uint8_t> &bytes) {
  const TempDir root;
  write_bytes(root / name, bytes);
  const auto validation = pipeline::validate_file(root / name);
  DOCTEST_CAPTURE(name);
  DOCTEST_CAPTURE(validation.reason);
  CHECK(validation.valid);
}

/// A folder to stage files in, and the one they are to end up in.
struct Staging {
  TempDir root;
  fs::path stage = root / ".import-tmp";
  fs::path destination = root / "Imported";
  std::string error;

  pipeline::ImportStager stager() const { return {stage, destination}; }
};

TEST_CASE("an import is summed up in words") {
  CHECK(pipeline::import_summary("songs", 3, 0) ==
        "Imported 3 files into songs.");
  CHECK(pipeline::import_summary("songs", 3, 4) ==
        "Imported 3 files into songs (4 files skipped.)");
  CHECK(pipeline::import_summary("songs", 1, 1) ==
        "Imported 1 file into songs (1 file skipped.)");
}

TEST_CASE("many files or large ones ask for confirmation") {
  CHECK(!pipeline::needs_confirmation(20, 2 * 1024 * 1024));
  CHECK(pipeline::needs_confirmation(21, 1));
  CHECK(pipeline::needs_confirmation(1, 2 * 1024 * 1024 + 1));
}

/// Every extension a format has.
std::vector<std::string> known_extensions() {
  std::vector<std::string> extensions;
  for (const auto &info : ym2612_format::all_formats()) {
    extensions.push_back("." + info.extension);
    for (const auto &alias : info.aliases) {
      extensions.push_back("." + alias);
    }
  }
  return extensions;
}

TEST_CASE("every format is read whatever the case of its extension") {
  for (const auto &extension : known_extensions()) {
    CHECK(pipeline::is_importable("file" + extension, false));
    std::string uppercase = extension;
    std::transform(
        uppercase.begin(), uppercase.end(), uppercase.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    CHECK(pipeline::is_importable("file" + uppercase, false));
  }
  CHECK(!pipeline::is_importable("file.txt", false));
}

// Every dispatch branch rejects a missing/corrupted header with a useful
// reason, including bank/container extensions that have no serializer.
TEST_CASE("a corrupt file is rejected with a reason") {
  const TempDir root;
  for (const auto &extension : known_extensions()) {
    const auto corrupt = root / ("corrupt" + extension);
    write_bytes(corrupt, {0xff, 0x00, 0xff});
    const auto rejected = pipeline::validate_file(corrupt);
    CHECK(!rejected.valid);
    CHECK(!rejected.reason.empty());
  }
}

TEST_CASE("a file of every writable format is accepted") {
  const auto patch = sample_patch();
  for (const auto &info : ym2612_format::all_formats()) {
    if (!info.can_read || !info.can_write ||
        info.format == ym2612_format::Format::Ginpkg) {
      continue;
    }
    const auto name = "valid." + info.extension;
    if (info.is_text) {
      const auto text = formats::adapter::serialize_text(info.format, patch);
      CHECK(text.has_value());
      check_accepted(name, bytes_of(*text));
    } else {
      const auto bytes = formats::adapter::serialize(info.format, patch);
      CHECK(bytes.has_value());
      check_accepted(name, *bytes);
    }
  }
}

TEST_CASE("a file of every read only format is accepted") {
  check_accepted("valid.dmf", make_dmf());
  check_accepted("valid.fur", make_fur(sample_patch()));
  check_accepted("valid.opm", bytes_of("//MiOPMdrv\n"
                                       "@:0 Test\n"
                                       "CH: 192 0 0 3 5 120 0\n"
                                       "M1: 31 0 0 5 2 0 0 15 3 0 0\n"
                                       "C1: 31 0 0 5 2 0 0 15 3 0 0\n"
                                       "M2: 31 0 0 5 2 0 0 15 3 0 0\n"
                                       "C2: 31 0 0 5 2 0 0 15 3 0 0\n"));
  check_accepted("valid.rym2612",
                 bytes_of("<PARAM id=\"Algorithm\" value=\"1\"/>"));
  check_accepted("valid.vgm", make_vgm({3}));
  check_accepted("valid.vgz", gzip_wrap(make_vgm({3})));
}

// Lightweight MML validation checks text shape only; it does not compile.
TEST_CASE("mml need not compile to be accepted") {
  check_accepted("loose.mml",
                 bytes_of("@ broken-but-textual instrument definition\n"));
}

// The first repository scan consumes the validation parse instead of opening
// a bank container a second time.
TEST_CASE("a validated package is not parsed again by the first scan") {
  const TempDir root;
  const auto package = root / "valid_pkg.ginpkg";
  CHECK(formats::ginpkg::save_patch(package, sample_patch()));
  const auto validation = pipeline::validate_file(package);
  CHECK(validation.valid);
  CHECK(validation.warmed_container != nullptr);

  pipeline::store_warmed_container(package, validation.warmed_container);
  patches::FilesystemPatchStorage storage(root, "warm", true);
  std::vector<patches::PatchEntry> tree;
  storage.append_entries(tree);
  CHECK(storage.containers_parsed() == 0);
  CHECK(!tree.empty());
}

TEST_CASE("a package needs only the versions of its history to be whole") {
  const TempDir root;
  const auto package = root / "package.ginpkg";
  CHECK(formats::ginpkg::save_patch(package, sample_patch()));
  CHECK(formats::ginpkg::save_patch(package, sample_patch()));
  auto files = read_package_files(package);

  files.emplace_back(std::string(32, 'a') + ".gin", "not a patch");
  write_package_files(package, files);
  CHECK(pipeline::validate_file(package).valid);

  for (auto &[name, text] : files) {
    if (name.ends_with(".gin") && name != "current.gin") {
      text = "not a patch";
    }
  }
  write_package_files(package, files);
  CHECK(!pipeline::validate_file(package).valid);
}

TEST_CASE("only metadata and patches with a plain path are importable") {
  CHECK(pipeline::is_patch_metadata(".ym2612/lead.dmp.json"));
  CHECK(pipeline::is_patch_metadata("bass/.ym2612/patches.json"));
  CHECK(pipeline::is_patch_metadata(".megatoy/patches.json"));
  CHECK(!pipeline::is_patch_metadata("bass/notes.json"));
  CHECK(!pipeline::is_patch_metadata(".ym2612/readme.txt"));
  CHECK(pipeline::is_importable("bass/lead.DMP", false));
  CHECK(!pipeline::is_importable(".ym2612/lead.dmp.json", false));
  CHECK(pipeline::is_importable(".ym2612/lead.dmp.json", true));
  CHECK(!pipeline::is_importable("movie.mov", true));
  CHECK(pipeline::safe_relative_path("a\\b//./c.dmp") ==
        fs::path("a") / "b" / "c.dmp");
  CHECK(pipeline::safe_relative_path("a/../b").empty());
  CHECK(pipeline::safe_relative_path("/./").empty());
}

TEST_CASE("a commit moves the validated files alone") {
  Staging import;
  write_text(import.stage / "nested" / "valid.mml", "@ valid\n");
  write_text(import.stage / "nested" / "rejected.txt", "unrelated\n");
  {
    auto stager = import.stager();
    CHECK(stager.commit({"nested/valid.mml"}, {}, import.error));
    CHECK(import.error.empty());
    CHECK(stager.committed());
  }
  CHECK(!fs::exists(import.stage));
  CHECK(fs::exists(import.destination / "nested" / "valid.mml"));
  CHECK(!fs::exists(import.destination / "nested" / "rejected.txt"));
}

TEST_CASE("a commit takes the metadata of its files along") {
  Staging import;
  write_text(import.stage / "lead.mml", "@ lead\n");
  write_text(import.stage / ".ym2612" / "lead.mml.json", "{}\n");
  write_text(import.stage / "notes.json", "{}\n");
  CHECK(import.stager().commit({"lead.mml"}, {".ym2612/lead.mml.json"},
                               import.error));
  CHECK(fs::exists(import.destination / ".ym2612" / "lead.mml.json"));
  CHECK(!fs::exists(import.destination / "notes.json"));
}

TEST_CASE("metadata alone is not imported") {
  Staging import;
  write_text(import.stage / ".ym2612" / "lead.mml.json", "{}\n");
  CHECK(!import.stager().commit({}, {".ym2612/lead.mml.json"}, import.error));
}

TEST_CASE("an aborted import leaves only what was there") {
  Staging import;
  const auto untouched = import.root / "Existing Workspace";
  write_text(import.stage / "pending.mml", "@ pending\n");
  write_text(untouched / "keep.txt", "keep\n");
  import.stager().abort();
  CHECK(!fs::exists(import.stage));
  CHECK(fs::exists(untouched / "keep.txt"));
  CHECK(!fs::exists(import.destination));
}

// For a sync that fails after the commit.
TEST_CASE("a commit can be rolled back") {
  Staging import;
  write_text(import.stage / "valid.mml", "@ valid\n");
  auto stager = import.stager();
  CHECK(stager.commit({"valid.mml"}, {}, import.error));
  CHECK(stager.rollback_commit(import.error));
  CHECK(!fs::exists(import.stage));
  CHECK(!fs::exists(import.destination));
}

} // namespace
