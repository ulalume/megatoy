#include "core/file_replace.hpp"
#include "platform/host.hpp"
#include "preference_storage.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <system_error>
#include <utility>

NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_ONLY_SERIALIZE(OpenPatchRecord, path, pinned)

namespace ui {
NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_ONLY_SERIALIZE(TypingKeysPreference, places,
                                                  octave_down, octave_up)
}

namespace {

using nlohmann::json;

/// What is stored under `key`, null where nothing is.
const json &at(const json &j, const char *key) {
  static const json nothing;
  const auto stored = j.find(key);
  return stored != j.end() ? *stored : nothing;
}

/// `target` takes the `T` stored under `key`. With none there, or a value of
/// another type, it stays as it is.
template <class Target, class T = Target>
void read(const json &j, const char *key, Target &target) {
  const auto stored = j.find(key);
  if (stored == j.end()) {
    return;
  }
  try {
    target = stored->get<T>();
  } catch (const json::exception &e) {
    std::cerr << "Ignoring the preference \"" << key << "\": " << e.what()
              << std::endl;
  }
}

/// The same for a keyboard's custom keys, each of their values on its own.
void read(const json &j, const char *key, ui::TypingKeysPreference &keys) {
  if (const json &stored = at(j, key); stored.is_object()) {
    read(stored, "places", keys.places);
    read(stored, "octave_down", keys.octave_down);
    read(stored, "octave_up", keys.octave_up);
  }
}

/// Every setting stored under "ui", as `visit(key, setting)`.
template <class Preferences, class Visit>
void visit_ui(Preferences &ui, const Visit &visit) {
  visit("show_midi_keyboard", ui.show_midi_keyboard);
  visit("show_patch_selector", ui.show_patch_selector);
  visit("show_wave_viewer", ui.show_waveform);
  visit("show_patch_lab", ui.show_patch_lab);
  visit("show_quick_edit", ui.show_quick_edit);
  visit("show_mml", ui.show_mml);
  visit("ym2612_chip_type", ui.ym2612_chip_type);
  visit("ym2612_core", ui.ym2612_core);
  visit("audio_buffer_frames", ui.audio_buffer_frames);
  visit("ui_scale", ui.ui_scale);
  visit("use_system_title_bar", ui.use_system_title_bar);
  visit("use_velocity", ui.use_velocity);
  visit("use_pitch_bend", ui.use_pitch_bend);
  visit("use_mod_wheel", ui.use_mod_wheel);
  visit("velocity_sensitivity_depth", ui.velocity_sensitivity_depth);
  visit("steal_oldest_note_when_full", ui.steal_oldest_note_when_full);
  visit("multi_operator_edit_absolute", ui.multi_operator_edit_absolute);
  visit("envelope_reference_midi_note", ui.envelope_reference_midi_note);
  visit("midi_keyboard_scale", ui.midi_keyboard_scale);
  visit("midi_keyboard_key", ui.midi_keyboard_key);
  visit("midi_keyboard_typing_octave", ui.midi_keyboard_typing_octave);
  visit("midi_keyboard_typing_upper_octave",
        ui.midi_keyboard_typing_upper_octave);
  visit("midi_keyboard_layout", ui.midi_keyboard_layout);
  visit("midi_keyboard_custom_keys", ui.midi_keyboard_custom_keys);
  visit("custom_typing_keys", ui.custom_typing_keys);
  visit("custom_typing_lower_keys", ui.custom_typing_lower_keys);
  visit("custom_typing_upper_keys", ui.custom_typing_upper_keys);
}

/// The one custom layout an older file kept, unless the user never changed it.
void read_legacy_typing_keys(const json &j,
                             std::optional<ui::LegacyTypingKeys> &keys) {
  if (!at(j, "custom_typing_layout_keys").is_array()) {
    return;
  }
  ui::LegacyTypingKeys legacy;
  read(j, "custom_typing_layout_keys", legacy.layout);
  // The built-in layout was once kept with a key for none at its end.
  if (legacy.layout.size() == ui::typing_layout_builtin_entry_count &&
      legacy.layout.back() == ui::typing_key_none) {
    legacy.layout.pop_back();
  }
  read(j, "custom_typing_octave_down_key", legacy.octave_down);
  read(j, "custom_typing_octave_up_key", legacy.octave_up);
  if (!legacy.untouched()) {
    keys = std::move(legacy);
  }
}

void read_ui(const json &j, UIPreferences &ui) {
  visit_ui(ui, [&j](const char *key, auto &setting) { read(j, key, setting); });
  // The two share one place: with both set, the keyboard shows.
  if (ui.show_midi_keyboard) {
    ui.show_patch_lab = false;
  }
  ui.ym2612_chip_type = std::clamp(ui.ym2612_chip_type, 0, 1);
  ui.ym2612_core = std::clamp(ui.ym2612_core, 0, 1);
  ui.velocity_sensitivity_depth =
      std::clamp(ui.velocity_sensitivity_depth, 0, 100);
  if (ui.midi_keyboard_layout == ui::typing_layout_once_custom) {
    ui.midi_keyboard_layout =
        static_cast<int>(ui::TypingKeyboardLayout::OneKeyboard);
    ui.midi_keyboard_custom_keys = true;
  }
  read_legacy_typing_keys(j, ui.legacy_custom_typing_keys);
}

void read_preferences(const json &j, PreferenceData &data) {
  if (const json &folders = at(j, "workspace_folders"); folders.is_array()) {
    data.workspace_folders.clear();
    for (const auto &folder : folders) {
      if (folder.is_string()) {
        data.workspace_folders.emplace_back(folder.get<std::string>());
      }
    }
  }
  read<std::filesystem::path, std::string>(j, "last_save_directory",
                                           data.last_save_directory);
  read(j, "last_patch_path", data.last_patch_path);
  if (const json &patches = at(j, "open_patches"); patches.is_array()) {
    data.open_patches.clear();
    for (const auto &patch : patches) {
      if (const json &path = at(patch, "path"); path.is_string()) {
        auto &record = data.open_patches.emplace_back();
        record.path = path.get<std::string>();
        read(patch, "pinned", record.pinned);
      }
    }
  }
  if (const json &active = at(j, "active_open_patch");
      active.is_number_integer()) {
    data.active_open_patch = active.get<int>();
  }
  read(j, "last_seen_version", data.last_seen_version);
  read(j, "show_builtin_presets", data.show_builtin_presets);

  std::string theme;
  read(j, "theme", theme);
  data.theme = ui::styles::theme_id_from_storage_key(theme, data.theme);

  if (const auto ui = j.find("ui"); ui != j.end()) {
    read_ui(*ui, data.ui_preferences);
  }
}

json preferences_json(const PreferenceData &data) {
  json folders = json::array();
  for (const auto &folder : data.workspace_folders) {
    folders.push_back(folder.string());
  }
  json ui;
  visit_ui(data.ui_preferences,
           [&ui](const char *key, const auto &setting) { ui[key] = setting; });
  if (const auto &legacy = data.ui_preferences.legacy_custom_typing_keys) {
    ui["custom_typing_layout_keys"] = legacy->layout;
    ui["custom_typing_octave_down_key"] = legacy->octave_down;
    ui["custom_typing_octave_up_key"] = legacy->octave_up;
  }
  return {{"workspace_folders", std::move(folders)},
          {"last_save_directory", data.last_save_directory.string()},
          {"last_patch_path", data.last_patch_path},
          {"open_patches", data.open_patches},
          {"active_open_patch", data.active_open_patch},
          {"last_seen_version", data.last_seen_version},
          {"show_builtin_presets", data.show_builtin_presets},
          {"theme", ui::styles::storage_key(data.theme)},
          {"ui", std::move(ui)}};
}

/// Moves a file that cannot be read out of the way of the next save.
void set_aside(const std::filesystem::path &file) {
  auto kept = file;
  kept += ".broken";
  std::error_code ec;
  megatoy::files::replace(file, kept, ec);
}

} // namespace

bool load_stored_preferences(const std::filesystem::path &file,
                             PreferenceData &data) {
  try {
    json j;
    if (platform::host::keeps_settings()) {
      const auto stored = platform::host::read_settings();
      if (!stored.has_value()) {
        return true;
      }
      j = json::parse(stored.value());
    } else {
      if (!std::filesystem::exists(file)) {
        return true;
      }
      std::ifstream stream(file, std::ios::binary);
      if (!stream) {
        throw std::runtime_error("the file cannot be opened");
      }
      stream >> j;
      if (!j.is_object()) {
        throw std::runtime_error("not a JSON object");
      }
    }
    read_preferences(j, data);
    return true;
  } catch (const std::exception &e) {
    std::cerr << "Error loading preferences: " << e.what() << std::endl;
    if (!platform::host::keeps_settings()) {
      set_aside(file);
    }
    return false;
  }
}

bool store_preferences(const std::filesystem::path &file,
                       const PreferenceData &data) {
  try {
    const auto text = preferences_json(data).dump(2);
    if (platform::host::keeps_settings()) {
      platform::host::write_settings(text);
      return true;
    }
    // The file a symbolic link leads to is replaced, not the link.
    std::error_code ec;
    const auto target = std::filesystem::weakly_canonical(file, ec);
    const bool written = megatoy::files::write_through_temporary(
        ec ? file : target, [&](const std::filesystem::path &temporary) {
          std::error_code folder_error;
          std::filesystem::create_directories(temporary.parent_path(),
                                              folder_error);
          std::ofstream stream(temporary, std::ios::binary);
          return static_cast<bool>(stream << text << std::flush);
        });
    if (!written) {
      std::cerr << "Failed to write the preferences file" << std::endl;
    }
    return written;
  } catch (const std::exception &e) {
    std::cerr << "Error saving preferences: " << e.what() << std::endl;
    return false;
  }
}
