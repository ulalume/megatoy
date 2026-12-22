#include "../test_check.hpp"
#include "platform/std_file_system.hpp"
#include "preferences/preference_storage.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <string>

namespace fs = std::filesystem;

namespace {

nlohmann::json read_json(const fs::path &path) {
  std::ifstream stream(path);
  CHECK(stream.good());
  return nlohmann::json::parse(stream);
}

nlohmann::json current_keys(nlohmann::json value) {
  value.erase("layout");
  value["ui"].erase("show_audio_controls");
  value["ui"].erase("show_patch_editor");
  value["ui"].erase("show_mml_console");
  value["ui"].erase("audio_load_reading");
  value["ui"].erase("show_preferences");
  return value;
}

void check_fixture(const fs::path &fixtures, const fs::path &output,
                   const char *name, const char *normalized,
                   const PreferenceData &expected) {
  platform::StdFileSystem vfs;
  PreferenceData loaded;
  CHECK(make_json_preference_storage(fixtures / name, vfs)->load(loaded));
  CHECK(loaded.theme == expected.theme);
  CHECK(loaded.ui_preferences == expected.ui_preferences);
  CHECK(make_json_preference_storage(output, vfs)->save(loaded));
  CHECK(read_json(output) == current_keys(read_json(fixtures / normalized)));
}

/// Every saved value differs from its default, so a field that stops loading
/// comes back changed in the saved copy.
void check_every_field_survives(const fs::path &fixtures,
                                const fs::path &output) {
  const auto all = read_json(fixtures / "every_field.json");
  const auto defaults = read_json(fixtures / "default.json");
  CHECK(all.size() == defaults.size());
  for (const auto &[key, value] : all.items()) {
    if (key != "ui") {
      CHECK(value != defaults.at(key));
    }
  }
  CHECK(all.at("ui").size() == defaults.at("ui").size());
  for (const auto &[key, value] : all.at("ui").items()) {
    CHECK(value != defaults.at("ui").at(key));
  }

  platform::StdFileSystem vfs;
  PreferenceData loaded;
  CHECK(make_json_preference_storage(fixtures / "every_field.json", vfs)
            ->load(loaded));
  CHECK(make_json_preference_storage(output, vfs)->save(loaded));
  CHECK(read_json(output) == current_keys(all));
}

void check_unknown_keys_are_ignored(const fs::path &fixtures,
                                    const fs::path &output) {
  const auto defaults = read_json(fixtures / "default.json");
  auto input = defaults;
  input["data_directory"] = "/unused";
  input["legacy_workspace_migration"] = 1;
  input["legacy_metadata_migration"] = 1;
  {
    std::ofstream stream(output);
    stream << input;
    CHECK(stream.good());
  }

  platform::StdFileSystem vfs;
  PreferenceData loaded;
  CHECK(make_json_preference_storage(output, vfs)->load(loaded));
  CHECK(make_json_preference_storage(output, vfs)->save(loaded));
  CHECK(read_json(output) == current_keys(defaults));
}

std::string read_text(const fs::path &path) {
  std::ifstream stream(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(stream), {}};
}

void write_text(const fs::path &path, const std::string &text) {
  std::ofstream stream(path, std::ios::binary);
  stream << text;
  CHECK(stream.good());
}

/// A value of another type is passed over alone; the rest is read.
void check_a_wrong_value_costs_only_itself(const fs::path &fixtures,
                                           const fs::path &output) {
  const auto all = read_json(fixtures / "every_field.json");
  const auto defaults = read_json(fixtures / "default.json");
  platform::StdFileSystem vfs;
  const auto check = [&](const nlohmann::json::json_pointer &at) {
    auto input = all;
    input[at] = nlohmann::json::object({{"unexpected", true}});
    write_text(output, input.dump());
    PreferenceData loaded;
    CHECK(make_json_preference_storage(output, vfs)->load(loaded));
    CHECK(make_json_preference_storage(output, vfs)->save(loaded));
    auto expected = all;
    expected[at] = defaults.at(at);
    // The two share one place: with both set, the keyboard shows.
    if (expected["ui"]["show_midi_keyboard"]) {
      expected["ui"]["show_patch_lab"] = false;
    }
    CHECK(read_json(output) == current_keys(expected));
  };
  for (const auto &[key, value] : all.items()) {
    if (key != "ui") {
      check(nlohmann::json::json_pointer("/" + key));
    }
  }
  for (const auto &[key, value] : all.at("ui").items()) {
    check(nlohmann::json::json_pointer("/ui/" + key));
  }
}

void check_an_unreadable_file_is_kept(const fs::path &fixtures,
                                      const fs::path &output) {
  auto kept = output;
  kept += ".broken";
  const auto whole = read_text(fixtures / "every_field.json");
  platform::StdFileSystem vfs;
  for (const auto &text :
       {whole.substr(0, whole.size() / 2), std::string{}, std::string{"[]"}}) {
    write_text(output, text);
    PreferenceData loaded;
    const auto storage = make_json_preference_storage(output, vfs);
    CHECK(!storage->load(loaded));
    CHECK(storage->save(loaded));
    CHECK(read_text(kept) == text);
    CHECK(storage->load(loaded));
  }
  fs::remove(kept);
}

void check_a_failed_save_leaves_the_file(const fs::path &fixtures,
                                         const fs::path &output) {
  const auto before = read_text(fixtures / "every_field.json");
  write_text(output, before);
  // A folder where the temporary file goes: it cannot be written.
  const auto blocked =
      output.parent_path() / ("." + output.filename().string() + ".tmp");
  fs::create_directories(blocked / "in the way");
  platform::StdFileSystem vfs;
  CHECK(!make_json_preference_storage(output, vfs)->save(PreferenceData{}));
  CHECK(read_text(output) == before);
  fs::remove_all(blocked);
}

} // namespace

int main(int argc, char **argv) {
  CHECK(argc == 2);
  const fs::path fixtures(argv[1]);
  const auto output = fs::temp_directory_path() /
                      "megatoy_preference_storage_compatibility.json";

  PreferenceData expected;
  check_fixture(fixtures, output, "default.json", "default.json", expected);
  check_fixture(fixtures, output, "terminated.json", "default.json", expected);

  expected.theme = ui::styles::ThemeId::ImGuiLight;
  expected.ui_preferences.show_waveform = false;
  expected.ui_preferences.ui_scale = 1.5f;
  // An older file's custom layout is One Keyboard with custom keys. Its keys
  // are kept as they were, for the GUI to turn into places, and saved beside
  // the places until then.
  expected.ui_preferences.midi_keyboard_custom_keys = true;
  expected.ui_preferences.legacy_custom_typing_keys =
      ui::LegacyTypingKeys{{571, 569, 548, 0}, 603, 605};
  check_fixture(fixtures, output, "older_custom.json", "custom.json", expected);
  check_fixture(fixtures, output, "custom.json", "custom.json", expected);
  check_every_field_survives(fixtures, output);
  check_unknown_keys_are_ignored(fixtures, output);
  check_a_wrong_value_costs_only_itself(fixtures, output);
  check_an_unreadable_file_is_kept(fixtures, output);
  check_a_failed_save_leaves_the_file(fixtures, output);

  fs::remove(output);
}
