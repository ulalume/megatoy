#include "preferences.hpp"
#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/layouts.hpp"
#include "gui/window_title.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/envelope/envelope_curve.hpp"
#include "gui/input/key_name_utils.hpp"
#include "gui/input/keyboard_typing.hpp"
#include "gui/input/typing_keyboard_layout.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/styles/theme.hpp"
#include "gui/ui_scale.hpp"
#include "platform/platform_config.hpp"
#include "side_list.hpp"
#include "view_patch_drop.hpp"
#include "ym2612/note.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace ui {

namespace {

/// The custom keys editor: the key in it that waits for a press.
struct CustomKeysEditorState {
  enum class Part { None, Slot, OctaveDown, OctaveUp };
  Part waiting = Part::None;
  /// Which keyboard's key waits, and for a slot which one.
  std::size_t keyboard = 0;
  std::size_t slot = 0;
  /// The places held when the editor last looked, to tell a key going down.
  std::array<bool, SDL_SCANCODE_COUNT> held{};

  bool waits_for(Part part, std::size_t on_keyboard,
                 std::size_t on_slot = 0) const {
    return waiting == part && keyboard == on_keyboard &&
           (part != Part::Slot || slot == on_slot);
  }

  /// Starts waiting for that key, or stops when it is the one waiting.
  void toggle(Part part, std::size_t on_keyboard, std::size_t on_slot = 0) {
    if (waits_for(part, on_keyboard, on_slot)) {
      waiting = Part::None;
      return;
    }
    waiting = part;
    keyboard = on_keyboard;
    slot = on_slot;
  }
};

CustomKeysEditorState &custom_keys_editor_state() {
  static CustomKeysEditorState state;
  return state;
}

/// Puts the key that has gone down since the editor last looked on the key
/// that waits for one. Escape stops the waiting and changes nothing.
void poll_custom_keys_capture(
    CustomKeysEditorState &state,
    const std::vector<TypingKeysPreference *> &keyboards) {
  SDL_Scancode pressed = SDL_SCANCODE_UNKNOWN;
  int count = 0;
  const bool *held = SDL_GetKeyboardState(&count);
  for (int code = SDL_SCANCODE_UNKNOWN + 1;
       code < std::min<int>(count, SDL_SCANCODE_COUNT); ++code) {
    if (held[code] && !state.held[code] && pressed == SDL_SCANCODE_UNKNOWN) {
      pressed = static_cast<SDL_Scancode>(code);
    }
    state.held[code] = held[code];
  }

  using Part = CustomKeysEditorState::Part;
  // The key that waited may have gone with its keyboard or its slot.
  if (state.keyboard >= keyboards.size() ||
      (state.waiting == Part::Slot &&
       state.slot >= keyboards[state.keyboard]->places.size())) {
    state.waiting = Part::None;
  }
  if (state.waiting == Part::None || pressed == SDL_SCANCODE_UNKNOWN) {
    return;
  }
  if (pressed != SDL_SCANCODE_ESCAPE) {
    auto &keys = *keyboards[state.keyboard];
    if (state.waiting == Part::Slot) {
      keys.places[state.slot] = pressed;
    } else if (state.waiting == Part::OctaveDown) {
      keys.octave_down = pressed;
    } else {
      keys.octave_up = pressed;
    }
  }
  state.waiting = Part::None;
}

/// A key's name as it is shown on the piano: short, and nothing for none.
std::string key_caption(SDL_Scancode place) {
  if (place == SDL_SCANCODE_UNKNOWN) {
    return "";
  }
  const std::string name = place_name(place);
  // A key put on by its press is seen even while its character is unknown.
  return name.empty() ? SDL_GetScancodeName(place) : name;
}

bool is_black_slot(std::size_t slot) {
  switch (slot % 12) {
  case 1:
  case 3:
  case 6:
  case 8:
  case 10:
    return true;
  default:
    return false;
  }
}

/// Whether a click or a long press asked to clear the item just drawn.
bool clear_requested() {
  return ImGui::IsItemHovered() &&
         ImGui::IsMouseReleased(ImGuiMouseButton_Right);
}

/**
 * The layout's slots as piano keys from C, each showing the keyboard key that
 * plays it: "?" while it waits for one, nothing for none, and in the warning
 * colour when another key has the same one. A click starts or stops waiting;
 * a right click (a long press on a touch screen) clears the slot.
 */
void render_layout_piano(CustomKeysEditorState &state, std::size_t keyboard,
                         std::vector<int> &slots,
                         const std::map<SDL_Scancode, int> &usage) {
  const std::size_t count = slots.size();
  std::size_t whites = 0;
  for (std::size_t slot = 0; slot < count; ++slot) {
    whites += is_black_slot(slot) ? 0 : 1;
  }
  const ImGuiStyle &style = ImGui::GetStyle();
  const float beside = ImGui::GetFrameHeight() + style.ItemSpacing.x;
  const float white_w = std::clamp((ImGui::GetContentRegionAvail().x - beside) /
                                       static_cast<float>(whites),
                                   ui::scale::px(20.0f), ui::scale::px(40.0f));
  const float white_h = ui::scale::px(110.0f);
  const float black_w = std::floor(white_w * 0.64f);
  const float black_h = std::floor(white_h * 0.6f);
  const float caption_h = ImGui::GetTextLineHeight();

  struct Slot {
    ImRect rect;
    std::size_t index;
    bool black;
  };
  std::vector<Slot> rects;
  rects.reserve(count);
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  float x = origin.x;
  for (std::size_t slot = 0; slot < count; ++slot) {
    if (is_black_slot(slot)) {
      const float left = std::floor(x - black_w * 0.5f);
      rects.push_back(
          {ImRect(left, origin.y, left + black_w, origin.y + black_h), slot,
           true});
    } else {
      const float left = std::floor(x);
      rects.push_back(
          {ImRect(left, origin.y, std::floor(x + white_w), origin.y + white_h),
           slot, false});
      x += white_w;
    }
  }
  const float width = std::max(x, rects.back().rect.Max.x) - origin.x;

  ImGui::InvisibleButton("##piano", ImVec2(width, white_h + caption_h));
  const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
  const bool clearing = clear_requested();
  if (clicked || clearing) {
    // Black keys sit on top of the white ones.
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Slot *hit = nullptr;
    for (const auto &slot : rects) {
      if (slot.rect.Contains(mouse) && (hit == nullptr || slot.black)) {
        hit = &slot;
      }
    }
    if (hit != nullptr) {
      if (clearing) {
        slots[hit->index] = ui::typing_place_none;
      } else {
        state.toggle(CustomKeysEditorState::Part::Slot, keyboard, hit->index);
      }
    }
  }

  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  const ImU32 border = styles::color_u32(styles::MegatoyCol::PianoKeyBorder);
  const auto draw_slot = [&](const Slot &slot) {
    const bool waiting = state.waits_for(CustomKeysEditorState::Part::Slot,
                                         keyboard, slot.index);
    const SDL_Scancode key =
        place_from_preference(slots[slot.index], SDL_SCANCODE_UNKNOWN);
    const auto used = usage.find(key);
    const bool duplicate = used != usage.end() && used->second > 1;
    using Col = styles::MegatoyCol;
    const Col fill =
        slot.black ? (waiting ? Col::PianoBlackKeyPressed : Col::PianoBlackKey)
                   : (waiting ? Col::PianoWhiteKeyPressed : Col::PianoWhiteKey);
    if (slot.black) {
      // Over the white keys, so the colour, translucent as the soft
      // keyboard's, goes on the window's background rather than on them.
      draw_list->AddRectFilled(slot.rect.Min, slot.rect.Max,
                               ImGui::GetColorU32(ImGuiCol_WindowBg));
    }
    draw_list->AddRectFilled(slot.rect.Min, slot.rect.Max,
                             styles::color_u32(fill));
    draw_list->AddRect(slot.rect.Min,
                       ImVec2(slot.rect.Max.x + 1.0f, slot.rect.Max.y), border);
    const std::string caption = waiting ? "?" : key_caption(key);
    const Col text = duplicate               ? Col::StatusWarning
                     : waiting || slot.black ? Col::TextOnBlackKey
                                             : Col::TextOnWhiteKey;
    const ImVec2 size = ImGui::CalcTextSize(caption.c_str());
    draw_list->AddText(
        ImVec2(slot.rect.Min.x + (slot.rect.GetWidth() - size.x) * 0.5f,
               slot.rect.Max.y - size.y - style.FramePadding.y),
        styles::color_u32(text), caption.c_str());
  };
  for (const auto &slot : rects) {
    if (!slot.black) {
      draw_slot(slot);
      if (slot.index % 12 == 0) {
        const std::string octave =
            slot.index == 0 ? "C" : "C+" + std::to_string(slot.index / 12);
        draw_list->AddText(
            ImVec2(slot.rect.Min.x + style.FramePadding.x, slot.rect.Max.y),
            styles::color_u32(styles::MegatoyCol::TextMuted), octave.c_str());
      }
    }
  }
  for (const auto &slot : rects) {
    if (slot.black) {
      draw_slot(slot);
    }
  }
}

/// An octave key's button: its key, "?" while waiting for one, and in the
/// warning colour when another key has the same one. A click starts or stops
/// waiting; a right click clears it.
void octave_key_button(const char *id, int &stored_key,
                       CustomKeysEditorState &state,
                       CustomKeysEditorState::Part part, std::size_t keyboard,
                       const std::map<SDL_Scancode, int> &usage) {
  const bool waiting = state.waits_for(part, keyboard);
  const SDL_Scancode key =
      place_from_preference(stored_key, SDL_SCANCODE_UNKNOWN);
  const auto used = usage.find(key);
  const bool duplicate = used != usage.end() && used->second > 1;
  const std::string caption = waiting ? "?" : key_caption(key);
  if (waiting) {
    ImGui::PushStyleColor(ImGuiCol_Button,
                          ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
  }
  if (duplicate) {
    ImGui::PushStyleColor(ImGuiCol_Text,
                          styles::color(styles::MegatoyCol::StatusWarning));
  }
  const bool clicked =
      ImGui::Button((caption + "##" + id).c_str(),
                    ImVec2(ImGui::GetFrameHeight() * 1.6f, 0.0f));
  ImGui::PopStyleColor((waiting ? 1 : 0) + (duplicate ? 1 : 0));
  if (clicked) {
    state.toggle(part, keyboard);
  }
  if (clear_requested()) {
    stored_key = ui::typing_place_none;
  }
}

/// The user's keys for the keyboards of `layout`, each as a piano with its
/// octave keys under it, the upper keyboard over the lower one.
void render_custom_keys_editor(UIPreferences &prefs,
                               TypingKeyboardLayout layout) {
  using Part = CustomKeysEditorState::Part;
  auto &state = custom_keys_editor_state();
  adopt_legacy_typing_keys(prefs);
  const auto standard = standard_typing_keys(layout);
  const auto keyboards = custom_typing_keys(prefs, layout);
  for (std::size_t i = 0; i < keyboards.size(); ++i) {
    fill_custom_typing_keys(*keyboards[i], standard[i]);
  }
  if (state.waiting != Part::None) {
    keep_typing_quiet();
  }
  poll_custom_keys_capture(state, keyboards);

  ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                     "Click a key, then press the keyboard key to put on it. "
                     "Right-click clears it.");

  std::map<SDL_Scancode, int> usage;
  const auto count_use = [&usage](int stored) {
    if (const auto key = place_from_preference(stored, SDL_SCANCODE_UNKNOWN);
        key != SDL_SCANCODE_UNKNOWN) {
      ++usage[key];
    }
  };
  for (const auto *keys : keyboards) {
    std::for_each(keys->places.begin(), keys->places.end(), count_use);
    count_use(keys->octave_down);
    count_use(keys->octave_up);
  }

  const ImVec2 square(ImGui::GetFrameHeight(), ImGui::GetFrameHeight());
  for (std::size_t i = keyboards.size(); i-- > 0;) {
    auto &keys = *keyboards[i];
    ImGui::PushID(static_cast<int>(i));
    if (keyboards.size() > 1) {
      if (i + 1 < keyboards.size()) {
        ImGui::Spacing();
      }
      ImGui::TextUnformatted(i == 0 ? "Lower" : "Upper");
    }

    render_layout_piano(state, i, keys.places, usage);

    // Slots are added and taken away at the top end.
    ImGui::SameLine();
    ImGui::BeginGroup();
    ImGui::BeginDisabled(keys.places.size() >=
                         ui::typing_layout_max_custom_slots);
    if (ImGui::Button("+", square)) {
      keys.places.push_back(ui::typing_place_none);
    }
    ImGui::EndDisabled();
    ImGui::BeginDisabled(keys.places.size() <=
                         ui::typing_layout_min_custom_slots);
    if (ImGui::Button("-", square)) {
      keys.places.pop_back();
    }
    ImGui::EndDisabled();
    ImGui::EndGroup();

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Octave");
    ImGui::SameLine();
    ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted), "Down");
    ImGui::SameLine();
    octave_key_button("octave_down", keys.octave_down, state, Part::OctaveDown,
                      i, usage);
    ImGui::SameLine();
    ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted), "Up");
    ImGui::SameLine();
    octave_key_button("octave_up", keys.octave_up, state, Part::OctaveUp, i,
                      usage);
    ImGui::PopID();
  }

  ImGui::Spacing();
  if (ImGui::Button("Reset")) {
    for (std::size_t i = 0; i < keyboards.size(); ++i) {
      *keyboards[i] = {};
      fill_custom_typing_keys(*keyboards[i], standard[i]);
    }
    state.waiting = Part::None;
  }

  std::string duplicates;
  for (const auto &[key, uses] : usage) {
    if (uses > 1) {
      duplicates += (duplicates.empty() ? "" : ", ") + key_caption(key);
    }
  }
  if (!duplicates.empty()) {
    ImGui::TextColored(styles::color(styles::MegatoyCol::StatusWarning),
                       "On more than one key: %s", duplicates.c_str());
  }
}

std::string scale_label(float factor) {
  return std::to_string(static_cast<int>(std::lround(factor * 100.0f))) + "%";
}

void render_ui_scale_combo(PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;

  std::vector<std::string> labels;
  labels.push_back(
      "Auto (" +
      scale_label(ui::scale::resolve(ui::scale::kAuto, context.display_scale)) +
      ")");
  for (const float factor : ui::scale::kChoices) {
    labels.push_back(scale_label(factor));
  }

  std::vector<const char *> label_pointers;
  label_pointers.reserve(labels.size());
  for (const auto &label : labels) {
    label_pointers.push_back(label.c_str());
  }

  int index = 0;
  for (int i = 0; i < static_cast<int>(std::size(ui::scale::kChoices)); ++i) {
    if (ui_prefs.ui_scale == ui::scale::kChoices[i]) {
      index = i + 1;
      break;
    }
  }

  if (ui::combo("Interface scale", &index, label_pointers.data(),
                static_cast<int>(label_pointers.size()))) {
    ui_prefs.ui_scale =
        index == 0 ? ui::scale::kAuto : ui::scale::kChoices[index - 1];
    if (context.apply_ui_scale) {
      context.apply_ui_scale(ui_prefs.ui_scale);
    }
  }
}

/// A section's title, a line's height below the section before it.
void section_title(const char *title, bool first = false) {
  if (!first) {
    ImGui::Dummy(ImVec2(0.0f, ImGui::GetTextLineHeight()));
  }
  ImGui::SeparatorText(title);
}

void render_appearance_page(PreferencesContext &context) {
  auto &prefs = context.preferences;
  auto &ui_prefs = context.ui_prefs;

  const auto &themes = ui::styles::available_themes();
  int current_theme_index = 0;
  auto current_theme = prefs.theme();
  for (int i = 0; i < static_cast<int>(themes.size()); ++i) {
    if (themes[i].id == current_theme) {
      current_theme_index = i;
      break;
    }
  }

  const char *theme_preview =
      themes.empty() ? "" : themes[current_theme_index].display_name;
  if (ui::begin_combo("Theme", theme_preview)) {
    for (int i = 0; i < static_cast<int>(themes.size()); ++i) {
      const bool is_selected = (i == current_theme_index);
      if (ImGui::Selectable(themes[i].display_name, is_selected)) {
        current_theme_index = i;
        auto selected_id = themes[i].id;
        prefs.set_theme(selected_id);
        if (context.apply_theme) {
          context.apply_theme(selected_id);
        }
      }
      if (is_selected) {
        ImGui::SetItemDefaultFocus();
      }
    }
    ui::end_combo();
  }

  render_ui_scale_combo(context);

  if (context.apply_title_bar &&
      ImGui::Checkbox("Use system title bar", &ui_prefs.use_system_title_bar)) {
    context.apply_title_bar(ui_prefs.use_system_title_bar);
  }
}

void render_editor_page(PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;

  section_title("Operators", true);
  static constexpr const char *multi_edit_modes[] = {
      "Relative (keep the distance between operators)",
      "Absolute (set every selected operator to the same value)"};
  int multi_edit_mode = ui_prefs.multi_operator_edit_absolute ? 1 : 0;
  if (ui::combo("Multi-operator edit", &multi_edit_mode, multi_edit_modes,
                static_cast<int>(std::size(multi_edit_modes)))) {
    ui_prefs.multi_operator_edit_absolute = multi_edit_mode == 1;
  }
  ImGui::TextWrapped("Applies while several operators are selected.");

  section_title("Envelope");
  int reference_note = std::clamp(ui_prefs.envelope_reference_midi_note,
                                  ui::envelope::kMinReferenceMidiNote,
                                  ui::envelope::kMaxReferenceMidiNote);
  // A slider over MIDI numbers showing the note it lands on, the same way the
  // keyboard's octave slider shows the range it covers.
  const std::string note_name =
      ym2612::Note::from_midi_note(static_cast<uint8_t>(reference_note)).name();
  if (ImGui::SliderInt("Reference note", &reference_note,
                       ui::envelope::kMinReferenceMidiNote,
                       ui::envelope::kMaxReferenceMidiNote,
                       note_name.c_str())) {
    ui_prefs.envelope_reference_midi_note = reference_note;
  }
  ImGui::TextWrapped(
      "The note the operator envelope graphs are drawn at. Only key scaling "
      "makes an envelope depend on pitch.");
}

// The folders and the built-in presets: where the library's patches come
// from.
void render_library_page(PreferencesContext &context) {
  ImGui::TextWrapped("megatoy reads patches from the folders you add here.");
  ImGui::Spacing();

  const auto &folders = context.preferences.workspace().folders();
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

    if (!context.preferences.workspace_folder_is_protected(folder.path)) {
      ImGui::SameLine();
      const char *remove_label =
          megatoy::platform::is_web() ? "Delete" : "Remove";
      if (ImGui::Button(remove_label)) {
        folder_to_remove = folder.path;
      }
    }

    ImGui::SameLine();
    if (!folder.available) {
      ImGui::TextColored(styles::color(styles::MegatoyCol::StatusError),
                         "%s (missing)", folder.name.c_str());
    } else if (!folder.writable) {
      ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                         "%s (read-only)", folder.name.c_str());
    } else {
      ImGui::TextUnformatted(folder.name.c_str());
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", folder.path.string().c_str());
    }

    // The first writable folder is where new patches land.
    if (folder.available && folder.writable &&
        context.preferences.workspace().default_save_folder() == folder.path) {
      ImGui::SameLine();
      ImGui::TextColored(styles::color(styles::MegatoyCol::TextHighlight),
                         "(default)");
    }

    ImGui::PopID();
  }

  ImGui::Spacing();
  if (ImGui::Button("Add Folder...")) {
    context.open_add_folder_dialog = true;
  }

  bool show_presets = context.preferences.show_builtin_presets();
  if (ImGui::Checkbox("Show built-in presets", &show_presets)) {
    context.preferences.set_show_builtin_presets(show_presets);
    if (context.sync_workspace) {
      context.sync_workspace();
    }
  }

  if (folder_to_remove) {
    if (context.remove_workspace_folder) {
      context.remove_workspace_folder(*folder_to_remove);
    }
  } else if (reorder) {
    context.preferences.reorder_workspace_folder(reorder->first,
                                                 reorder->second);
    if (context.sync_workspace) {
      context.sync_workspace();
    }
  }
}

void render_sound_page(PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;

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

  section_title("Audio");
  // The frames the device ends up with, where the app chooses them: the web's
  // audio worklet renders in the browser's own fixed blocks.
  const int platform_default = context.default_audio_buffer_frames;
  if (platform_default > 0) {
    std::vector<std::string> buffer_labels;
    std::vector<const char *> buffer_label_pointers;
    buffer_labels.reserve(std::size(kAudioBufferChoices));
    for (const int frames : kAudioBufferChoices) {
      buffer_labels.push_back(std::to_string(frames) + " frames" +
                              (frames == platform_default ? " (default)" : ""));
    }
    for (const auto &label : buffer_labels) {
      buffer_label_pointers.push_back(label.c_str());
    }

    const int selected_frames = ui_prefs.audio_buffer_frames > 0
                                    ? ui_prefs.audio_buffer_frames
                                    : platform_default;
    int buffer_index = 0;
    for (int i = 0; i < static_cast<int>(std::size(kAudioBufferChoices)); ++i) {
      if (kAudioBufferChoices[i] == selected_frames) {
        buffer_index = i;
        break;
      }
    }
    if (ui::combo("Buffer size", &buffer_index, buffer_label_pointers.data(),
                  static_cast<int>(buffer_label_pointers.size()))) {
      ui_prefs.audio_buffer_frames = kAudioBufferChoices[buffer_index];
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

void render_midi_page(PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;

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
  if (!context.midi_status_message.empty()) {
    ImGui::TextWrapped("%s", context.midi_status_message.c_str());
  }
  if (context.show_web_midi_button) {
    if (context.web_midi_button_disabled) {
      ImGui::BeginDisabled();
    }
    if (ImGui::Button("Enable WebMIDI")) {
      if (context.request_web_midi) {
        context.request_web_midi();
      }
    }
    if (context.web_midi_button_disabled) {
      ImGui::EndDisabled();
    }
  }

  if (context.connected_midi_devices.empty()) {
    ImGui::TextUnformatted("No MIDI devices detected.");
  } else {
    ImGui::Text("Connected Devices (%zu)",
                context.connected_midi_devices.size());
    ImGui::Indent();
    for (const auto &name : context.connected_midi_devices) {
      ImGui::BulletText("%s", name.c_str());
    }
    ImGui::Unindent();
  }
}

/// The computer's keyboard, played as a piano.
void render_keyboard_page(PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;

  static constexpr const char *kLayouts[] = {"One Keyboard", "Two Keyboards"};
  constexpr TypingKeyboardLayout kLayoutValues[] = {
      TypingKeyboardLayout::OneKeyboard, TypingKeyboardLayout::TwoKeyboards};
  const auto stored = clamp_layout_pref(ui_prefs.midi_keyboard_layout);
  ui_prefs.midi_keyboard_layout = static_cast<int>(stored);
  int current_layout = static_cast<int>(
      std::find(std::begin(kLayoutValues), std::end(kLayoutValues), stored) -
      std::begin(kLayoutValues));
  // A key waiting for a press stops waiting when its keyboard goes.
  auto &editor = custom_keys_editor_state();
  if (ui::combo("Layout", &current_layout, kLayouts,
                static_cast<int>(std::size(kLayouts)))) {
    ui_prefs.midi_keyboard_layout =
        static_cast<int>(kLayoutValues[current_layout]);
    editor.waiting = CustomKeysEditorState::Part::None;
  }
  if (ImGui::Checkbox("Use custom keys", &ui_prefs.midi_keyboard_custom_keys)) {
    editor.waiting = CustomKeysEditorState::Part::None;
  }
  if (ui_prefs.midi_keyboard_custom_keys) {
    ImGui::Spacing();
    render_custom_keys_editor(ui_prefs,
                              clamp_layout_pref(ui_prefs.midi_keyboard_layout));
  }
}

} // namespace

void render_preferences_window(const char *title, PreferencesContext &context) {
  auto &ui_prefs = context.ui_prefs;
  const bool open_sound_tab = std::exchange(context.open_sound_tab, false);
  const bool focus =
      std::exchange(context.open_preferences, false) || open_sound_tab;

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
        render_appearance_page(context);
        break;
      case 1:
        render_library_page(context);
        break;
      case 2:
        render_editor_page(context);
        break;
      case kSoundPage:
        render_sound_page(context);
        break;
      case 4:
        render_midi_page(context);
        break;
      default:
        render_keyboard_page(context);
        break;
      }
    }
    ImGui::EndChild();
    ImGui::PopID();
  }

  view_patch_drop_target();
  ImGui::End();

  // The flag is consumed by the main menu, which owns the single folder
  // picker so the two entry points cannot open it twice.
}
} // namespace ui
