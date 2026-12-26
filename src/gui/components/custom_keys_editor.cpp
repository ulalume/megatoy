#include "custom_keys_editor.hpp"

#include "core/types.hpp"
#include "gui/input/key_name_utils.hpp"
#include "gui/input/keyboard_typing.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>
#include <map>
#include <string>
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
  /// The layout and the frame the editor was last drawn with: a key waits only
  /// while both go on.
  TypingKeyboardLayout layout{};
  int drawn = 0;

  bool waits() const {
    return waiting != Part::None && drawn >= ImGui::GetFrameCount() - 1;
  }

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
  return !is_white_key(all_keys[slot % 12]);
}

/// Whether a click or a long press asked to clear the item just drawn.
bool clear_requested() {
  return ImGui::IsItemHovered() &&
         ImGui::IsMouseReleased(ImGuiMouseButton_Right);
}

/// The layout's slots as piano keys from C, each with the key that plays it,
/// "?" while it waits for one, in the warning colour when another slot has the
/// same. A click starts or stops waiting; a right click clears the slot.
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

} // namespace

bool capturing_custom_key() { return custom_keys_editor_state().waits(); }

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
  if (!state.waits() || state.layout != layout) {
    state.waiting = Part::None;
  }
  state.layout = layout;
  state.drawn = ImGui::GetFrameCount();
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

} // namespace ui
