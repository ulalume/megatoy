#include "formats/ginpkg.hpp"
#include "formats/patch_loader.hpp"
#include "formats/patch_registry.hpp"
#include "formats/ym2612_format_adapter.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "support/vgm.hpp"
#include "ym2612/patch.hpp"
#include "ym2612/playback.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace {

ym2612::Patch make_sample_patch() {
  ym2612::Patch patch;
  patch.name = "roundtrip";
  patch.channel.left_speaker = true;
  patch.channel.right_speaker = true;
  patch.instrument.feedback = 3;
  patch.instrument.algorithm = 2;

  // Give every operator a distinct value in every field, so a writer that
  // mixes up operator order or drops a field cannot pass by coincidence.
  for (int op = 0; op < 4; ++op) {
    auto &settings = patch.instrument.operators[op];
    settings.attack_rate = static_cast<uint8_t>(10 + op);
    settings.decay_rate = static_cast<uint8_t>(5 + op);
    settings.sustain_rate = static_cast<uint8_t>(3 + op);
    settings.release_rate = static_cast<uint8_t>(2 + op);
    settings.sustain_level = static_cast<uint8_t>(4 + op);
    settings.total_level = static_cast<uint8_t>(20 + op * 7);
    settings.key_scale = static_cast<uint8_t>(op % 4);
    settings.multiple = static_cast<uint8_t>(1 + op);
  }
  return patch;
}

// The instrument parameters every supported format is able to represent.
// Formats differ on panning, LFO and detune, so those are checked only where
// the format claims to carry them.
void check_core_matches(const ym2612::Patch &expected,
                        const ym2612::Patch &actual) {
  CHECK(expected.instrument.algorithm == actual.instrument.algorithm);
  CHECK(expected.instrument.feedback == actual.instrument.feedback);
  for (int op = 0; op < 4; ++op) {
    DOCTEST_CAPTURE(op);
    const auto &a = expected.instrument.operators[op];
    const auto &b = actual.instrument.operators[op];
    CHECK(a.attack_rate == b.attack_rate);
    CHECK(a.decay_rate == b.decay_rate);
    CHECK(a.sustain_rate == b.sustain_rate);
    CHECK(a.release_rate == b.release_rate);
    CHECK(a.sustain_level == b.sustain_level);
    CHECK(a.total_level == b.total_level);
    CHECK(a.key_scale == b.key_scale);
    CHECK(a.multiple == b.multiple);
  }
}

// Formats that carry the full megatoy patch, so equality must hold exactly.
bool is_lossless(const std::string &extension) {
  return extension == ".ginpkg" || extension == ".dmp" || extension == ".fui" ||
         extension == ".mml";
}

/// The one patch in a package that `patch` was saved as.
ym2612::Patch through_package(const ym2612::Patch &patch) {
  const TempDir dir;
  const auto path = formats::ginpkg::save_patch(dir, patch, "package").value();
  const auto loaded = formats::load_patch_from_file(path);
  CHECK(loaded.status == formats::PatchLoadStatus::Success);
  CHECK(loaded.patches.size() == 1);
  return loaded.patches[0];
}

std::string mml_of(const ym2612::Patch &patch,
                   const ym2612::PlaybackSettings &settings) {
  const auto mml = formats::adapter::serialize_text(
      ym2612_format::Format::Mml, ym2612::written(patch, settings));
  CHECK(mml.has_value());
  return *mml;
}

TEST_CASE("a package gives back the patch saved in it") {
  const auto patch = make_sample_patch();
  CHECK(through_package(patch) == patch);

  // How a patch is played is neither saved with it nor read back.
  auto played = patch;
  played.global = {true, true, 5};
  played.channel.left_speaker = false;
  played.instrument.operators[2].enable = false;
  CHECK(through_package(played) == patch);
}

// MML names the LFO menu's rate, on or off, for a patch the LFO reaches, and
// leaves the LFO out of one it does not.
TEST_CASE("mml names the lfo of a patch it reaches") {
  ym2612::PlaybackSettings settings;
  settings.lfo_enable = false;
  settings.lfo_frequency = 5;
  auto patch = make_sample_patch();
  patch.channel.amplitude_modulation_sensitivity = 1;
  patch.channel.frequency_modulation_sensitivity = 2;
  CHECK(mml_of(patch, settings).find("'lforate 6' 'lfo 1 2'") !=
        std::string::npos);

  patch.channel.amplitude_modulation_sensitivity = 0;
  patch.channel.frequency_modulation_sensitivity = 0;
  CHECK(mml_of(patch, settings).find("lfo") == std::string::npos);
}

// Driving this from save_formats() means a format added upstream is covered
// here the moment it appears.
TEST_CASE("every writable format survives a save and a load") {
  const TempDir dir;
  const auto patch = make_sample_patch();
  const auto &registry = formats::PatchRegistry::instance();
  std::vector<std::string> covered;
  for (const auto &info : registry.save_formats()) {
    DOCTEST_CAPTURE(info.extension);
    const auto path = dir / ("roundtrip" + info.extension);
    CHECK((info.is_text ? registry.write_text(info.extension, patch, path)
                        : registry.write(info.extension, patch, path)));

    const auto loaded = formats::load_patch_from_file(path);
    DOCTEST_CAPTURE(loaded.message);
    CHECK(loaded.status != formats::PatchLoadStatus::Failure);
    CHECK(!loaded.patches.empty());
    check_core_matches(patch, loaded.patches[0]);
    if (is_lossless(info.extension)) {
      CHECK(loaded.patches[0] == patch);
    }
    covered.push_back(info.extension);
  }

  // Guard against the registry quietly losing a format.
  for (const char *required : {".dmp", ".fui", ".mml", ".vgi", ".eif"}) {
    CHECK(std::find(covered.begin(), covered.end(), required) != covered.end());
  }
  // .gin is read only.
  CHECK(std::find(covered.begin(), covered.end(), ".gin") == covered.end());
}

TEST_CASE("the save formats have an order and are named extension first") {
  const auto formats = formats::PatchRegistry::instance().save_formats();
  const std::vector<std::string> expected_order = {".dmp", ".fui", ".eif",
                                                   ".tfi", ".vgi", ".mml"};
  CHECK(formats.size() >= expected_order.size());
  for (std::size_t i = 0; i < expected_order.size(); ++i) {
    CHECK(formats[i].extension == expected_order[i]);
  }

  CHECK(formats[0].display_name() == ".dmp (DefleMask Preset)");
  CHECK(formats[1].display_name() == ".fui (Furnace Instrument)");
  // A format with only one of the two halves still reads sensibly.
  const formats::SaveFormatInfo unlabelled{".gin", "", false};
  const formats::SaveFormatInfo extensionless{"", "megatoy", false};
  CHECK(unlabelled.display_name() == ".gin");
  CHECK(extensionless.display_name() == "megatoy");
}

// A register log holds as many instruments as it keys on, like a bank. The
// registry has to send .vgz to the handler of .vgm, the one extension
// ym2612_format lists.
TEST_CASE("a register log loads as several instruments") {
  CHECK(formats::adapter::is_multi_patch(ym2612_format::Format::Vgm));
  const TempDir dir;
  const auto vgm = make_vgm({2, 3});
  write_bytes(dir / "two.vgm", vgm);
  write_bytes(dir / "two.vgz", gzip_wrap(vgm));
  for (const auto *name : {"two.vgm", "two.vgz"}) {
    DOCTEST_CAPTURE(name);
    const auto loaded = formats::load_patch_from_file(dir / name);
    CHECK(loaded.status == formats::PatchLoadStatus::MultiInstrument);
    CHECK(loaded.patches.size() >= 2);
    CHECK(loaded.patches[0].instrument.algorithm !=
          loaded.patches[1].instrument.algorithm);
  }
}

// A file explicitly named .dmp keeps the legacy best-effort behaviour even
// when its tail is truncated. The format registry supplies that explicit
// format choice; hint-less sniffing in ym2612_format remains strict.
TEST_CASE("a truncated dmp loads as far as it goes") {
  const TempDir dir;
  const auto patch = make_sample_patch();
  auto dmp = formats::adapter::serialize(ym2612_format::Format::Dmp, patch);
  CHECK(dmp.has_value());
  dmp->resize(40);
  write_bytes(dir / "truncated.dmp", *dmp);
  const auto loaded = formats::load_patch_from_file(dir / "truncated.dmp");
  CHECK(loaded.status == formats::PatchLoadStatus::Success);
  CHECK(loaded.patches.size() == 1);
  CHECK(loaded.patches[0].instrument.algorithm == patch.instrument.algorithm);
}

TEST_CASE("the formats of other programs are readable") {
  const auto readable = formats::adapter::readable_extensions();
  for (const char *required : {".dmf", ".fur", ".opm", ".tfi", ".rym2612",
                               ".vgi", ".eif", ".vgm", ".vgz"}) {
    CHECK(std::find(readable.begin(), readable.end(), required) !=
          readable.end());
  }
}

} // namespace
