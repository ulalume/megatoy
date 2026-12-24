#include "preferences.hpp"
#include "app/library_actions.hpp"
#include "app/services.hpp"
#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/components/custom_keys_editor.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/gui_manager.hpp"
#include "gui/input/typing_keyboard_layout.hpp"
#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/styles/theme.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#include "midi/midi_backend.hpp"
#include "platform/platform_config.hpp"
#include "platform/system_text.hpp"
#include "side_list.hpp"
#include "view_patch_drop.hpp"
#include "ym2612/envelope_curve.hpp"
#include "ym2612/note.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ui {

namespace {

std::string scale_label(float factor) {
  return std::to_string(std::lround(factor * 100.0f)) + "%";
}

/// A section's title, a line's height below the section before it.
void section_title(const char *title, bool first = false) {
  if (!first) {
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
  }
  ImGui::SeparatorText(title);
}

void render_appearance_page(UiContext &ctx) {
  auto &prefs = ctx.services.preference_manager;
  auto &ui_prefs = ctx.state.prefs;

  auto theme = prefs.theme();
  if (choice_combo("Theme", theme, styles::available_themes(),
                   &styles::ThemeDefinition::display_name,
                   &styles::ThemeDefinition::id)) {
    prefs.set_theme(theme);
    ctx.gui.set_theme(theme);
  }

  std::vector<float> scales{ui::scale::kAuto};
  scales.insert(scales.end(), std::begin(ui::scale::kChoices),
                std::end(ui::scale::kChoices));
  if (choice_combo("Interface scale", ui_prefs.ui_scale, scales,
                   [&ctx](float choice) {
                     return choice != ui::scale::kAuto
                                ? scale_label(choice)
                                : "Auto (" +
                                      scale_label(ui::scale::resolve(
                                          choice, ctx.gui.display_scale())) +
                                      ")";
                   })) {
    ctx.gui.apply_ui_scale(ui_prefs.ui_scale);
  }

  if (!platform::is_web() &&
      ImGui::Checkbox("Use system title bar", &ui_prefs.use_system_title_bar)) {
    window_chrome::use_system_title_bar(ui_prefs.use_system_title_bar);
  }
}

void render_editor_page(UIPreferences &ui_prefs) {
  section_title("Operators", true);
  static constexpr bool kModes[] = {false, true};
  choice_combo("Multi-operator edit", ui_prefs.multi_operator_edit_absolute,
               kModes, [](bool absolute) {
                 return absolute ? "Absolute (set every selected operator to "
                                   "the same value)"
                                 : "Relative (keep the distance between "
                                   "operators)";
               });
  ImGui::TextWrapped("Applies while several operators are selected.");

  section_title("Envelope");
  int reference_note =
      std::clamp(ui_prefs.envelope_reference_midi_note,
                 ym2612::kMinReferenceMidiNote, ym2612::kMaxReferenceMidiNote);
  // A slider over MIDI numbers showing the note it lands on, the same way the
  // keyboard's octave slider shows the range it covers.
  const std::string note_name =
      ym2612::Note::from_midi_note(static_cast<uint8_t>(reference_note)).name();
  if (ImGui::SliderInt("Reference note", &reference_note,
                       ym2612::kMinReferenceMidiNote,
                       ym2612::kMaxReferenceMidiNote, note_name.c_str())) {
    ui_prefs.envelope_reference_midi_note = reference_note;
  }
  ImGui::TextWrapped(
      "The note the operator envelope graphs are drawn at. Only key scaling "
      "makes an envelope depend on pitch.");
}

// The folders and the built-in presets: where the library's patches come
// from.
void render_library_page(UiContext &ctx) {
  auto &preferences = ctx.services.preference_manager;
  ImGui::TextWrapped("megatoy reads patches from the folders you add here.");
  ImGui::Spacing();

  const auto &folders = preferences.workspace().folders();
  if (folders.empty()) {
    ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                       "No folders added yet.");
  }

  std::optional<std::filesystem::path> folder_to_remove;
  std::optional<std::pair<std::size_t, std::size_t>> reorder;

  for (std::size_t i = 0; i < folders.size(); ++i) {
    const auto &folder = folders[i];
    ImGui::PushID(static_cast<int>(i));

    ImGui::BeginDisabled(i == 0);
    if (ImGui::ArrowButton("##up", ImGuiDir_Up)) {
      reorder = {i, i - 1};
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(i + 1 >= folders.size());
    if (ImGui::ArrowButton("##down", ImGuiDir_Down)) {
      reorder = {i, i + 1};
    }
    ImGui::EndDisabled();

    if (!preferences.workspace_folder_is_protected(folder.path)) {
      ImGui::SameLine();
      const char *remove_label = platform::is_web() ? "Delete" : "Remove";
      if (ImGui::Button(remove_label)) {
        folder_to_remove = folder.path;
      }
    }

    ImGui::SameLine();
    const std::string name = platform::composed(folder.name);
    if (!folder.available) {
      ImGui::TextColored(styles::color(styles::MegatoyCol::StatusError),
                         "%s (missing)", name.c_str());
    } else if (!folder.writable) {
      ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                         "%s (read-only)", name.c_str());
    } else {
      ImGui::TextUnformatted(name.c_str());
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", platform::composed(folder.path.string()).c_str());
    }

    // The first writable folder is where new patches land.
    if (folder.available && folder.writable &&
        preferences.workspace().default_save_folder() == folder.path) {
      ImGui::SameLine();
      ImGui::TextColored(styles::color(styles::MegatoyCol::TextHighlight),
                         "(default)");
    }

    ImGui::PopID();
  }

  ImGui::Spacing();
  if (ImGui::Button(platform::is_web() ? "Import Folder..."
                                       : "Add Folder...")) {
    ctx.state.open_add_folder_dialog = true;
  }

  bool show_presets = preferences.show_builtin_presets();
  if (ImGui::Checkbox("Show built-in presets", &show_presets)) {
    preferences.set_show_builtin_presets(show_presets);
    ctx.services.patch_session.sync_workspace();
  }

  if (folder_to_remove) {
    app::request_workspace_folder_removal(ctx, *folder_to_remove);
  } else if (reorder) {
    preferences.reorder_workspace_folder(reorder->first, reorder->second);
    ctx.services.patch_session.sync_workspace();
  }
}

/// `platform_default` is the frames the audio device uses when the buffer
/// preference is unset.
void render_sound_page(UIPreferences &ui_prefs, int platform_default) {
  section_title("Emulation", true);
  static constexpr const char *cores[] = {"Nuked-OPN2 (accurate)",
                                          "ymfm (fast)"};
  ui_prefs.ym2612_core = std::clamp(ui_prefs.ym2612_core, 0, 1);
  ui::combo("Core", &ui_prefs.ym2612_core, cores,
            static_cast<int>(std::size(cores)));

  static constexpr const char *chip_types[] = {
      "YM2612 (Model 1, DAC distortion)", "YM3438 (Model 2, clean)"};
  ui_prefs.ym2612_chip_type = std::clamp(ui_prefs.ym2612_chip_type, 0, 1);
  ui::combo("Chip", &ui_prefs.ym2612_chip_type, chip_types,
            static_cast<int>(std::size(chip_types)));

  // 0 on the web: its audio worklet renders in the browser's fixed blocks.
  if (platform_default > 0) {
    section_title("Audio");
    int frames = ui_prefs.audio_buffer_frames > 0 ? ui_prefs.audio_buffer_frames
                                                  : platform_default;
    if (choice_combo("Buffer size", frames, kAudioBufferChoices,
                     [platform_default](int choice) {
                       return std::to_string(choice) + " frames" +
                              (choice == platform_default ? " (default)" : "");
                     })) {
      ui_prefs.audio_buffer_frames = frames;
    }
    ImGui::TextWrapped("Lower values reduce latency but increase the risk of "
                       "audio dropouts.");
  }

  section_title("Channels");
  // Not a MIDI setting: the channel allocator runs the same whichever
  // keyboard the note arrived from.
  ImGui::Checkbox("Steal oldest note when all 6 channels are busy",
                  &ui_prefs.steal_oldest_note_when_full);
}

void render_midi_page(UiContext &ctx) {
  auto &ui_prefs = ctx.state.prefs;

  section_title("Velocity", true);
  ImGui::Checkbox("Use MIDI velocity", &ui_prefs.use_velocity);
  if (!ui_prefs.use_velocity) {
    ImGui::TextWrapped("Notes play at full velocity.");
  }
  ImGui::SliderInt("Velocity sensitivity", &ui_prefs.velocity_sensitivity_depth,
                   0, 100, "%d%%");

  section_title("Controllers");
  ImGui::Checkbox("Use pitch bend", &ui_prefs.use_pitch_bend);
  ImGui::Checkbox("Use mod wheel (vibrato)", &ui_prefs.use_mod_wheel);

  section_title("Devices");
  const auto status =
      ctx.midi
          ? ctx.midi->status()
          : MidiBackend::StatusInfo{.message = "MIDI backend unavailable."};
  if (!status.message.empty()) {
    ImGui::TextWrapped("%s", status.message.c_str());
  }
  if (status.show_enable_button && ImGui::Button("Enable WebMIDI")) {
    ctx.midi->request_access();
  }

  const auto &devices = ctx.state.connected_midi_inputs;
  if (devices.empty()) {
    ImGui::TextUnformatted("No MIDI devices detected.");
  } else {
    ImGui::Text("Connected Devices (%zu)", devices.size());
    ImGui::Indent();
    for (const auto &name : devices) {
      ImGui::BulletText("%s", name.c_str());
    }
    ImGui::Unindent();
  }
}

/// The computer's keyboard, played as a piano.
void render_keyboard_page(UIPreferences &ui_prefs) {
  static constexpr TypingKeyboardLayout kLayouts[] = {
      TypingKeyboardLayout::OneKeyboard, TypingKeyboardLayout::TwoKeyboards};
  auto layout = clamp_layout_pref(ui_prefs.midi_keyboard_layout);
  if (choice_combo("Layout", layout, kLayouts, [](TypingKeyboardLayout choice) {
        return choice == TypingKeyboardLayout::OneKeyboard ? "One Keyboard"
                                                           : "Two Keyboards";
      })) {
    stop_custom_keys_capture();
  }
  ui_prefs.midi_keyboard_layout = static_cast<int>(layout);
  if (ImGui::Checkbox("Use custom keys", &ui_prefs.midi_keyboard_custom_keys)) {
    stop_custom_keys_capture();
  }
  if (ui_prefs.midi_keyboard_custom_keys) {
    ImGui::Spacing();
    render_custom_keys_editor(ui_prefs, layout);
  }
}

} // namespace

void render_preferences_window(const char *title, UiContext &ctx) {
  auto &state = ctx.state;
  const bool open_sound_tab =
      std::exchange(state.open_sound_preferences, false);
  const bool focus =
      std::exchange(state.open_preferences, false) || open_sound_tab;

  ImGui::SetNextWindowSize(ui::scale::px(ImVec2(480, 260)),
                           ImGuiCond_FirstUseEver);
  if (focus) {
    ImGui::SetNextWindowFocus();
  }

  // A tab of its own at the right end of the top right group, which stays
  // there.
  areas::keep_in_area(areas::Area::Main, title, 0, 0,
                      ImGuiTabItemFlags_Trailing | ImGuiTabItemFlags_NoReorder);
  if (ImGuiDockNode *corner = layouts::top_right_node();
      corner != nullptr && !areas::holds_side_view(*corner)) {
    const ImGuiWindow *window = ImGui::FindWindowByName(title);
    if (window != nullptr && window->DockId != corner->ID) {
      ImGui::SetNextWindowDockID(corner->ID, ImGuiCond_Always);
    }
  }
  const bool visible =
      ui::begin_window(title, nullptr, ImGuiWindowFlags_NoMove);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", PREFERENCES_TITLE);
  }
  if (visible) {
    static constexpr const char *kPages[] = {"Appearance", "Library", "Editor",
                                             "Sound",      "MIDI",    "Keyboard"};
    constexpr int kSoundPage = 3;
    const int page = side_list("##preference_pages", kPages,
                               open_sound_tab ? kSoundPage : -1);
    // Each page scrolls on its own, beside the list, and keeps its own place.
    // MIDI in particular is taller than the window once a few devices show
    // up.
    ImGui::PushID(page);
    if (ImGui::BeginChild("##preference_page")) {
      switch (page) {
      case 0:
        render_appearance_page(ctx);
        break;
      case 1:
        render_library_page(ctx);
        break;
      case 2:
        render_editor_page(state.prefs);
        break;
      case kSoundPage:
        render_sound_page(state.prefs,
                          ctx.services.audio_manager.default_buffer_frames());
        break;
      case 4:
        render_midi_page(ctx);
        break;
      default:
        render_keyboard_page(state.prefs);
        break;
      }
    }
    ImGui::EndChild();
    ImGui::PopID();
  }

  view_patch_drop_target();
  ImGui::End();
}
} // namespace ui
