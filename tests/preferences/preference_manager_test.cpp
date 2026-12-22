#include "platform/std_file_system.hpp"
#include "preferences/preference_manager.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "system/path_service.hpp"

#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct TestEnvironment {
  fs::path root;
  platform::StdFileSystem file_system;
  megatoy::system::PathService directories;

  explicit TestEnvironment(const fs::path &path)
      : root(path), directories(file_system, root / "config") {
    write_text(directories.paths().preferences_file, "{}");
  }
};

TEST_CASE("settings are persisted without waiting for destruction") {
  const TempDir root;
  TestEnvironment env(root);
  PreferenceManager preferences(env.directories);
  CHECK(preferences.is_initialized());
  CHECK(preferences.last_patch_path().empty());
  CHECK(preferences.get_imgui_ini_file() ==
        env.directories.paths().imgui_ini_file);
  preferences.set_last_patch_path(
      (fs::path("Bass") / "warm.gin").generic_string());
  preferences.set_last_seen_version("v1.2.3");
  preferences.set_show_builtin_presets(false);
  preferences.set_theme(ui::styles::ThemeId::ImGuiLight);
  const std::vector<OpenPatchRecord> records{{"warm.gin", true},
                                             {"cold.gin", false}};
  preferences.set_open_patches(records, 1);
  auto ui = preferences.ui_preferences();
  ui.ui_scale = 1.5f;
  ui.show_waveform = false;
  ui.use_mod_wheel = true;
  ui.velocity_sensitivity_depth = 37;
  ui.ym2612_chip_type = 1;
  ui.ym2612_core = static_cast<int>(ym2612::CoreType::Nuked);
  ui.envelope_reference_midi_note = 72;
  preferences.set_ui_preferences(ui);
  preferences.set_ui_preferences(ui);
  preferences.set_last_seen_version("v1.2.3");
  PreferenceManager loaded(env.directories);
  CHECK(loaded.last_patch_path() == preferences.last_patch_path());
  CHECK(loaded.last_seen_version() == "v1.2.3");
  CHECK(!loaded.show_builtin_presets());
  CHECK(loaded.theme() == ui::styles::ThemeId::ImGuiLight);
  CHECK(loaded.open_patches() == records);
  CHECK(loaded.load_preferences());
  CHECK(loaded.open_patches() == records);
  CHECK(loaded.load_preferences());
  CHECK(loaded.open_patches() == records);
  CHECK(loaded.active_open_patch() == 1);
  CHECK(loaded.ui_preferences() == ui);

  const auto stored = read_json(env.directories.paths().preferences_file);
  CHECK(stored.at("last_patch_path") == "Bass/warm.gin");
  const auto &stored_ui = stored.at("ui");
  CHECK(stored_ui.at("velocity_sensitivity_depth") == 37);
  CHECK(stored_ui.at("ym2612_chip_type") == 1);
  CHECK(stored_ui.at("ym2612_core") ==
        static_cast<int>(ym2612::CoreType::Nuked));
  CHECK(stored_ui.at("envelope_reference_midi_note") == 72);
}

TEST_CASE("workspace changes survive reload and reject invalid moves") {
  const TempDir root;
  TestEnvironment env(root);
  const auto a = fs::weakly_canonical(root / "A");
  const auto b = fs::weakly_canonical(root / "B");
  const auto renamed = fs::weakly_canonical(root / "Renamed");
  fs::create_directories(a);
  fs::create_directories(b);
  PreferenceManager preferences(env.directories);
  CHECK(preferences.add_workspace_folder(a));
  CHECK(preferences.add_workspace_folder(b));
  CHECK(!preferences.add_workspace_folder(a));
  CHECK(!preferences.reorder_workspace_folder(0, 9));
  CHECK(!preferences.remove_workspace_folder(root / "absent"));
  CHECK(!preferences.rename_workspace_folder(root / "absent", renamed));
  CHECK(preferences.reorder_workspace_folder(1, 0));
  fs::rename(a, renamed);
  CHECK(preferences.rename_workspace_folder(a, renamed));
  {
    PreferenceManager loaded(env.directories);
    CHECK((loaded.workspace().paths() == std::vector<fs::path>{b, renamed}));
  }
  CHECK(preferences.remove_workspace_folder(b));
  PreferenceManager loaded(env.directories);
  CHECK((loaded.workspace().paths() == std::vector<fs::path>{renamed}));
}

TEST_CASE("last save directory falls back when the remembered folder is gone") {
  const TempDir root;
  TestEnvironment env(root);
  const auto workspace = fs::weakly_canonical(root / "patches");
  const auto exported = root / "exports";
  fs::create_directories(workspace);
  fs::create_directories(exported);
  PreferenceManager preferences(env.directories);
  CHECK(preferences.last_save_directory() ==
        megatoy::system::PathService::default_documents_directory());
  CHECK(preferences.add_workspace_folder(workspace));
  CHECK(preferences.last_save_directory() == workspace);
  preferences.set_last_save_directory(exported);
  preferences.set_last_save_directory({});
  CHECK(preferences.last_save_directory() == exported);
  {
    PreferenceManager loaded(env.directories);
    CHECK(loaded.last_save_directory() == exported);
  }
  fs::remove_all(exported);
  CHECK(preferences.last_save_directory() == workspace);
  fs::remove_all(workspace);
  CHECK(preferences.refresh_workspace_availability());
  CHECK(!preferences.refresh_workspace_availability());
  CHECK(preferences.last_save_directory() ==
        megatoy::system::PathService::default_documents_directory());
}

TEST_CASE("malformed reload and failed save preserve current settings") {
  const TempDir root;
  TestEnvironment env(root);
  PreferenceManager preferences(env.directories);
  preferences.set_last_seen_version("v1.0.0");
  auto ui = preferences.ui_preferences();
  ui.ui_scale = 2.0f;
  preferences.set_ui_preferences(ui);
  const auto file = env.directories.paths().preferences_file;
  write_text(file, "{broken JSON");
  CHECK(!preferences.load_preferences());
  CHECK(preferences.last_seen_version() == "v1.0.0");
  CHECK(preferences.ui_preferences() == ui);
  fs::remove(file);
  fs::create_directory(file);
  CHECK(!preferences.save_preferences());
  CHECK(preferences.ui_preferences() == ui);
  fs::remove(file);
  CHECK(preferences.save_preferences());
  PreferenceManager loaded(env.directories);
  CHECK(loaded.last_seen_version() == "v1.0.0");
  CHECK(loaded.ui_preferences() == ui);
}

TEST_CASE("windows are shown by default") {
  const UIPreferences preferences;
  CHECK(preferences.show_patch_selector);
}

TEST_CASE("failed preferences load can be repaired") {
  const TempDir root;
  platform::StdFileSystem fs;
  const auto config = root / "corrupt-preferences-config";
  write_text(config / "preferences.json", R"({"workspace_folders":[)");

  {
    megatoy::system::PathService paths(fs, config);
    PreferenceManager preferences(paths);
    CHECK(preferences.workspace().empty());
    CHECK(preferences.save_preferences());
  }

  CHECK(read_json(config / "preferences.json").at("workspace_folders").empty());
}

TEST_CASE("a chip out of range is brought into it") {
  const TempDir root;
  TestEnvironment env(root);
  const auto load = [&env](const char *key, int value) {
    write_text(env.directories.paths().preferences_file,
               nlohmann::json{{"ui", {{key, value}}}}.dump());
    return PreferenceManager(env.directories).ui_preferences();
  };
  CHECK(load("ym2612_chip_type", -7).ym2612_chip_type == 0);
  CHECK(load("ym2612_chip_type", 8).ym2612_chip_type == 1);
  // An unknown core falls back to the default.
  CHECK(load("ym2612_core", 9).ym2612_core ==
        static_cast<int>(ym2612::CoreType::Ymfm));
}

TEST_CASE("normal workspace folder removal") {
  const TempDir root;
  platform::StdFileSystem fs;
  const auto config = root / "normal-removal-config";
  const auto folder = root / "normal-removal-folder";
  std::filesystem::create_directories(folder);
  megatoy::system::PathService paths(fs, config);
  PreferenceManager preferences(paths);
  CHECK(preferences.workspace().empty());
  CHECK(preferences.add_workspace_folder(folder));
  CHECK(preferences.remove_workspace_folder(folder / "."));
  CHECK(preferences.workspace().empty());
}

} // namespace
