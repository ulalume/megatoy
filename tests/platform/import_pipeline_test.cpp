#include "formats/ginpkg.hpp"
#include "formats/ym2612_format_adapter.hpp"
#include "patches/filesystem_patch_storage.hpp"
#include "patches/patch_repository.hpp"
#include "platform/import_pipeline.hpp"
#include "platform/std_file_system.hpp"
#include "ym2612/patch.hpp"

#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include <algorithm>
#include <filesystem>
#include <miniz.h>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
namespace pipeline = platform::import_pipeline;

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

std::vector<std::uint8_t> make_vgm() {
  std::vector<std::uint8_t> commands;
  for (int slot = 0; slot < 4; ++slot) {
    const auto base = static_cast<std::uint8_t>(slot * 4);
    const std::uint8_t writes[][2] = {
        {static_cast<std::uint8_t>(0x30 + base), 0x01},
        {static_cast<std::uint8_t>(0x40 + base), 0x10},
        {static_cast<std::uint8_t>(0x50 + base), 0x1f},
        {static_cast<std::uint8_t>(0x60 + base), 0x08},
        {static_cast<std::uint8_t>(0x70 + base), 0x04},
        {static_cast<std::uint8_t>(0x80 + base), 0x45},
        {static_cast<std::uint8_t>(0x90 + base), 0x00},
    };
    for (const auto &write : writes) {
      commands.insert(commands.end(), {0x52, write[0], write[1]});
    }
  }
  commands.insert(commands.end(), {0x52, 0xb0, 0x2b, 0x52, 0x28, 0xf0, 0x66});
  std::vector<std::uint8_t> bytes(0x40, 0);
  bytes[0] = 'V';
  bytes[1] = 'g';
  bytes[2] = 'm';
  bytes[3] = ' ';
  put_u32(bytes, 0x08, 0x150);
  put_u32(bytes, 0x2c, 7670453);
  put_u32(bytes, 0x34, 0x0c);
  bytes.insert(bytes.end(), commands.begin(), commands.end());
  put_u32(bytes, 0x04, static_cast<std::uint32_t>(bytes.size() - 4));
  return bytes;
}

std::vector<std::uint8_t> gzip_wrap(const std::vector<std::uint8_t> &plain) {
  std::size_t deflated_size = 0;
  void *deflated = tdefl_compress_mem_to_heap(plain.data(), plain.size(),
                                              &deflated_size, 128);
  CHECK(deflated != nullptr);
  std::vector<std::uint8_t> bytes = {0x1f, 0x8b, 0x08, 0, 0, 0, 0, 0, 0, 0xff};
  const auto *deflated_bytes = static_cast<const std::uint8_t *>(deflated);
  bytes.insert(bytes.end(), deflated_bytes, deflated_bytes + deflated_size);
  mz_free(deflated);
  append_u32(bytes, static_cast<std::uint32_t>(
                        mz_crc32(MZ_CRC32_INIT, plain.data(), plain.size())));
  append_u32(bytes, static_cast<std::uint32_t>(plain.size()));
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

// The web filter and repository browser must never drift apart.
TEST_CASE("the extensions are those of the repository") {
  const auto extensions = patches::PatchRepository::supported_extensions();
  CHECK(extensions == pipeline::supported_extensions());
  for (const auto &extension : extensions) {
    CHECK(pipeline::supports_extension(extension));
    std::string uppercase = extension;
    std::transform(
        uppercase.begin(), uppercase.end(), uppercase.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    CHECK(pipeline::supports_extension(uppercase));
  }
  CHECK(!pipeline::supports_extension(".txt"));
}

// Every dispatch branch rejects a missing/corrupted header with a useful
// reason, including bank/container extensions that have no serializer.
TEST_CASE("a corrupt file is rejected with a reason") {
  const TempDir root;
  for (const auto &extension : pipeline::supported_extensions()) {
    const auto corrupt = root / ("corrupt" + extension);
    write_bytes(corrupt, {0xff, 0x00, 0xff});
    const auto rejected = pipeline::validate_file(corrupt);
    CHECK(!rejected.valid);
    CHECK(!rejected.reason.empty());
  }
}

TEST_CASE("a file of every writable format is accepted") {
  const auto patch = sample_patch();
  for (const auto &info : formats::adapter::known_formats()) {
    if (!info.can_read || !info.can_write ||
        info.format == ym2612_format::Format::Ginpkg) {
      continue;
    }
    const auto name = "valid" + formats::adapter::extension_for(info.format);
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
  check_accepted("valid.vgm", make_vgm());
  check_accepted("valid.vgz", gzip_wrap(make_vgm()));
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
  const auto package =
      formats::ginpkg::save_patch(root, sample_patch(), "valid_pkg");
  CHECK(package.has_value());
  const auto validation = pipeline::validate_file(*package);
  CHECK(validation.valid);
  CHECK(validation.warmed_container != nullptr);

  pipeline::store_warmed_container(*package, validation.warmed_container);
  platform::StdFileSystem file_system;
  patches::FilesystemPatchStorage storage(file_system, root, "warm", true);
  std::vector<patches::PatchEntry> tree;
  storage.append_entries(tree);
  CHECK(storage.container_parse_count_for_testing() == 0);
  CHECK(!tree.empty());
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
