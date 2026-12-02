#include "footer_bar.hpp"

#include "gui/components/common.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/named_slider.hpp"
#include "gui/components/panel.hpp"
#include "gui/components/preferences.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "ym2612/chip.hpp"
#include "ym2612/operator_edit.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <imgui.h>
#include <imgui_internal.h>
#include <iterator>
#include <string>

namespace ui {

namespace {

// Full scale on the graph is the render deadline: 1.0 means a block took as
// long to produce as it takes to play.
constexpr float kLoadWarningLevel = 0.7f;
constexpr float kLoadGraphWidth = 32.0f;
// How far back the graph reaches: long enough that a glitch is still on
// screen once the ear has noticed it and the eye has arrived.
constexpr float kLoadWindowMs = 10000.0f;
constexpr std::size_t kMaxLoadColumns = 256;

/// The bar's height over its items' frame height, before the interface's
/// scale.
constexpr float kBarPadding = 8.0f;

// The drawn window, folded to one column per pixel by taking the highest
// value in each. Peak, average and the dropout flags are taken over the
// samples the columns were folded from, so every reading describes the span
// the graph draws.
struct LoadWindow {
  std::array<float, kMaxLoadColumns> columns{};
  /// Set where any sample folded into the column broke the output.
  std::array<bool, kMaxLoadColumns> dropouts{};
  std::size_t count = 0;
  float peak = 0.0f;
  float average = 0.0f;
};

LoadWindow load_window(const audio::LoadMeter::History &history, float width) {
  LoadWindow out;
  if (history.count == 0) {
    return out;
  }
  const std::size_t wanted =
      history.slot_ms > 0.0f
          ? static_cast<std::size_t>(kLoadWindowMs / history.slot_ms) + 1
          : history.count;
  const std::size_t used = std::min(history.count, wanted);
  const std::size_t first = history.count - used;
  const std::size_t columns = std::min<std::size_t>(
      kMaxLoadColumns,
      std::max<std::size_t>(2, static_cast<std::size_t>(width)));
  out.count = std::min(columns, used);
  double total = 0.0;
  for (std::size_t i = 0; i < used; ++i) {
    const std::size_t column =
        out.count < 2 ? 0 : i * (out.count - 1) / (used - 1);
    const float value = history.values[first + i];
    out.columns[column] = std::max(out.columns[column], value);
    out.dropouts[column] = out.dropouts[column] || audio::is_dropout(value);
    out.peak = std::max(out.peak, value);
    total += static_cast<double>(value);
  }
  out.average = static_cast<float>(total / static_cast<double>(used));
  return out;
}

void draw_load_graph(const Panel &panel, const LoadWindow &window) {
  const float width = panel.max.x - panel.min.x;
  const float height = panel.max.y - panel.min.y;

  const ImU32 warning = styles::color_u32(styles::MegatoyCol::StatusWarning);
  const ImU32 trace = ImGui::GetColorU32(ImGuiCol_PlotLines);

  const float threshold_y = panel.max.y - height * kLoadWarningLevel;
  panel.draw_list->AddLine(ImVec2(panel.min.x, threshold_y),
                           ImVec2(panel.max.x, threshold_y),
                           color_with_alpha(warning, 0.5f));

  if (window.count < 2) {
    return;
  }

  // The newest column sits on the right edge, older ones running left from it,
  // so a window that is not full yet grows leftwards instead of stretching.
  const float step = width / static_cast<float>(window.count - 1);

  // A dropout is a moment rather than a level, so it is marked across the
  // full height of the column it fell in and drawn under the trace.
  for (std::size_t i = 0; i < window.count; ++i) {
    if (!window.dropouts[i]) {
      continue;
    }
    const float x = panel.min.x + step * static_cast<float>(i);
    panel.draw_list->AddLine(ImVec2(x, panel.min.y), ImVec2(x, panel.max.y),
                             warning);
  }

  const auto point = [&](std::size_t index) {
    const float value = std::clamp(window.columns[index], 0.0f, 1.0f);
    const float x = panel.min.x + step * static_cast<float>(index);
    return ImVec2(x, panel.max.y - height * value);
  };
  const auto over_threshold = [&](std::size_t index) {
    return window.columns[index] > kLoadWarningLevel;
  };

  // Split into runs so a segment touching a sample over the threshold is
  // stroked in the warning colour.
  ImU32 run_color = (over_threshold(0) || over_threshold(1)) ? warning : trace;
  panel.draw_list->PathClear();
  panel.draw_list->PathLineTo(point(0));
  for (std::size_t i = 1; i < window.count; ++i) {
    const ImU32 color =
        (over_threshold(i - 1) || over_threshold(i)) ? warning : trace;
    if (color != run_color) {
      panel.draw_list->PathStroke(run_color, ImDrawFlags_None, 1.0f);
      panel.draw_list->PathClear();
      panel.draw_list->PathLineTo(point(i - 1));
      run_color = color;
    }
    panel.draw_list->PathLineTo(point(i));
  }
  panel.draw_list->PathStroke(run_color, ImDrawFlags_None, 1.0f);
}

/// The graph's readings in words, for its tooltip and the top of its menu.
void render_load_status(const LoadWindow &window) {
  ImGui::TextUnformatted("Sound Processing Load");
  ImGui::Text("  Peak %.0f%%   Average %.0f%%",
              static_cast<double>(window.peak) * 100.0,
              static_cast<double>(window.average) * 100.0);
}

/// The remedies for a high load. Each one that has nothing left to give is
/// disabled and says so.
void render_load_menu(FooterBarContext &context, const LoadWindow &window) {
  auto &ui_prefs = context.ui_prefs;

  render_load_status(window);
  ImGui::SeparatorText("Improve Performance");

  const bool core_at_best =
      ui_prefs.ym2612_core == static_cast<int>(ym2612::CoreType::Ymfm);
  if (ImGui::MenuItem(core_at_best ? "Switch Core to ymfm (Already Set)"
                                   : "Switch Core to ymfm...",
                      nullptr, false, !core_at_best)) {
    context.open_sound_preferences = true;
  }

  // Only where the app chooses the buffer: the web's audio worklet renders
  // in the browser's own fixed blocks.
  if (context.default_audio_buffer_frames > 0) {
    const int largest_buffer =
        kAudioBufferChoices[std::size(kAudioBufferChoices) - 1];
    const int buffer_frames = ui_prefs.audio_buffer_frames > 0
                                  ? ui_prefs.audio_buffer_frames
                                  : context.default_audio_buffer_frames;
    const bool buffer_at_best = buffer_frames >= largest_buffer;
    if (ImGui::MenuItem(buffer_at_best ? "Increase Buffer Size (Already Set)"
                                       : "Increase Buffer Size...",
                        nullptr, false, !buffer_at_best)) {
      context.open_sound_preferences = true;
    }
  }
}

/// Which operators sound, as the LFO's settings how the patch is played
/// rather than the patch. A carrier is marked so; the menu stays open as
/// they are switched.
void operator_menu_items(std::array<bool, 4> &enabled, uint8_t algorithm) {
  ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
  // "Carrier" stands where a shortcut would, in the items' own colour.
  ImGui::PushStyleColor(ImGuiCol_TextDisabled,
                        ImGui::GetStyleColorVec4(ImGuiCol_Text));
  for (int slot = 0; slot < 4; ++slot) {
    const std::string name = "OP" + std::to_string(slot + 1);
    bool &on = enabled[static_cast<std::size_t>(slot)];
    if (ImGui::MenuItem(
            name.c_str(),
            ym2612::is_carrier(slot, algorithm) ? "Carrier" : nullptr, on)) {
      on = !on;
    }
  }
  ImGui::PopStyleColor();
  ImGui::PopItemFlag();
}

/// Whether every operator that reaches the output is muted, leaving the
/// patch silent.
bool carriers_muted(const std::array<bool, 4> &enabled, uint8_t algorithm) {
  for (int slot = 0; slot < 4; ++slot) {
    if (ym2612::is_carrier(slot, algorithm) &&
        enabled[static_cast<std::size_t>(slot)]) {
      return false;
    }
  }
  return true;
}

/**
 * The LFO's switch and rate, one width. They are how the patch is played
 * rather than the patch, so they mark nothing modified and are not saved with
 * it (ym2612/playback.hpp).
 */
void lfo_menu_items(ym2612::PlaybackSettings &playback) {
  // The chip's eight rates.
  static const char *const kRates[] = {"3.98 Hz", "5.56 Hz", "6.02 Hz",
                                       "6.37 Hz", "6.88 Hz", "9.63 Hz",
                                       "48.1 Hz", "72.2 Hz"};
  const float width =
      named_slider_fit_width("Frequency", "48.1 Hz") + ui::scale::px(48.0f);
  const float left = ImGui::GetCursorScreenPos().x;
  ImGui::Checkbox("LFO Enabled", &playback.lfo_enable);
  // The rest of its row, out to the slider's right end, switches it too.
  const ImVec2 box_max = ImGui::GetItemRectMax();
  const float rest = left + width - box_max.x;
  if (rest > 0.0f) {
    const float height = ImGui::GetItemRectSize().y;
    ImGui::SameLine(0.0f, 0.0f);
    if (ImGui::InvisibleButton("##lfo_enabled_rest", ImVec2(rest, height))) {
      playback.lfo_enable = !playback.lfo_enable;
    }
  }
  ImGui::BeginDisabled(!playback.lfo_enable);
  int rate = std::clamp<int>(playback.lfo_frequency, 0, 7);
  ImGui::SetNextItemWidth(width);
  if (named_slider_int("Frequency", &rate, 0, 7, kRates[rate])) {
    playback.lfo_frequency = static_cast<uint8_t>(rate);
  }
  ImGui::EndDisabled();
}

/// How wide a button of the bar is around a label `text_width` wide.
float button_width(float text_width) {
  return text_width + ImGui::GetStyle().FramePadding.x * 2.0f;
}

/**
 * A button of the bar at `x`, the bar's frame height tall and centred in it,
 * highlighted while its popup `popup` is open. Pressing it opens the popup
 * above it, right-aligned with it, or closes it when open. Its label is
 * drawn by the caller.
 */
bool bar_button(const char *id, const char *popup, float x, float width) {
  ImGuiWindow *bar = ImGui::GetCurrentWindow();
  const float height = ImGui::GetFrameHeight();
  ImGui::SetCursorScreenPos(
      ImVec2(x, bar->Pos.y + (bar->Size.y - height) * 0.5f));
  const bool open = ImGui::IsPopupOpen(popup);
  const bool pressed = ImGui::Selectable(
      id, open, ImGuiSelectableFlags_NoAutoClosePopups, ImVec2(width, height));
  const ImVec2 max = ImGui::GetItemRectMax();
  if (pressed && !open) {
    ImGui::OpenPopup(popup);
  }
  // Its right edge on the button's, so it stays inside the window.
  if (ImGui::IsPopupOpen(popup)) {
    ImGui::SetNextWindowPos(ImVec2(max.x, bar->Pos.y), ImGuiCond_Always,
                            ImVec2(1.0f, 1.0f));
  }
  return pressed;
}

/// `text` in the middle of the last item, in `color`.
void label_last_item(const char *text, ImU32 color) {
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const ImVec2 size = ImGui::CalcTextSize(text);
  ImGui::GetWindowDrawList()->AddText(
      ImVec2(min.x + (max.x - min.x - size.x) * 0.5f,
             min.y + (max.y - min.y - size.y) * 0.5f),
      color, text);
}

/// The LFO's switch, its label "LFO On" or "LFO Off", faint while off.
void lfo_button(ym2612::PlaybackSettings &playback, float x, float width) {
  bar_button("##lfo", "##lfo_menu", x, width);
  label_last_item(playback.lfo_enable ? "LFO On" : "LFO Off",
                  playback.lfo_enable
                      ? ImGui::GetColorU32(ImGuiCol_Text)
                      : styles::color_u32(styles::MegatoyCol::TextMuted));
  if (ui::begin_popup("##lfo_menu")) {
    lfo_menu_items(playback);
    ui::end_popup();
  }
}

constexpr char kOperatorLabel[] = "OP 1234";

/**
 * The operators' switches, labelled "OP 1234" with a muted one's number
 * faint, in the warning colour when every carrier is muted.
 */
void operator_button(std::array<bool, 4> &enabled, uint8_t algorithm, float x,
                     float width) {
  bar_button("##operators", "##operator_menu", x, width);
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const ImVec2 size = ImGui::CalcTextSize(kOperatorLabel);
  ImVec2 pos(min.x + (max.x - min.x - size.x) * 0.5f,
             min.y + (max.y - min.y - size.y) * 0.5f);
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  const bool muted = carriers_muted(enabled, algorithm);
  const ImU32 shown =
      muted ? styles::color_u32(styles::MegatoyCol::StatusWarning)
            : ImGui::GetColorU32(ImGuiCol_Text);
  const auto put = [&](const char *part, ImU32 color) {
    draw_list->AddText(pos, color, part);
    pos.x += ImGui::CalcTextSize(part).x;
  };
  put("OP ", shown);
  for (int slot = 0; slot < 4; ++slot) {
    const char digit[] = {static_cast<char>('1' + slot), '\0'};
    put(digit, enabled[static_cast<std::size_t>(slot)]
                   ? shown
                   : styles::color_u32(styles::MegatoyCol::TextMuted));
  }

  if (ui::begin_popup("##operator_menu")) {
    operator_menu_items(enabled, algorithm);
    if (muted) {
      ImGui::Separator();
      ImGui::TextColored(styles::color(styles::MegatoyCol::StatusWarning),
                         "All carriers muted: no sound");
    }
    ui::end_popup();
  }
}

/// The load graph at `x`, its readings in a tooltip and its remedies in a
/// menu opened from it.
void load_meter(FooterBarContext &context, float x, float width) {
  const LoadWindow window =
      load_window(context.audio_load.history(), width);
  ImGuiWindow *bar = ImGui::GetCurrentWindow();
  const ImVec2 size(width, ImGui::GetFrameHeight());
  ImGui::SetCursorScreenPos(
      ImVec2(x, bar->Pos.y + (bar->Size.y - size.y) * 0.5f));
  const Panel panel = begin_panel(size, "##audio_load");
  const bool clicked = ImGui::IsItemClicked();
  const bool hovered = ImGui::IsItemHovered();
  draw_load_graph(panel, window);
  end_panel(panel);

  if (hovered && !ImGui::IsPopupOpen("##audio_load_menu") &&
      ImGui::BeginTooltip()) {
    render_load_status(window);
    ImGui::EndTooltip();
  }
  if (clicked) {
    ImGui::OpenPopup("##audio_load_menu");
  }
  if (ImGui::IsPopupOpen("##audio_load_menu")) {
    // Its right edge on the graph's, above the bar.
    ImGui::SetNextWindowPos(ImVec2(panel.max.x, bar->Pos.y), ImGuiCond_Always,
                            ImVec2(1.0f, 1.0f));
  }
  if (ui::begin_popup("##audio_load_menu")) {
    render_load_menu(context, window);
    ui::end_popup();
  }
}

/// A panel's switch at `x`, coloured as a tab: as the shown one while the
/// panel shows, lit under the pointer otherwise. Its icon is faint while the
/// panel is hidden, and its title is its tooltip. Returns whether it was
/// pressed.
bool panel_switch(const char *id, const char *icon, const char *title,
                  bool shown, float x) {
  ImGuiWindow *bar = ImGui::GetCurrentWindow();
  const float size = ImGui::GetFrameHeight();
  ImGui::SetCursorScreenPos(
      ImVec2(x, bar->Pos.y + (bar->Size.y - size) * 0.5f));
  const bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
  const ImU32 fill = ImGui::GetColorU32(
      shown ? ImGuiCol_TabSelected
            : (ImGui::IsItemHovered() ? ImGuiCol_TabHovered : ImGuiCol_Tab));
  ImGui::GetWindowDrawList()->AddRectFilled(
      ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), fill,
      ImGui::GetStyle().TabRounding);
  label_last_item(icon, shown
                            ? ImGui::GetColorU32(ImGuiCol_Text)
                            : styles::color_u32(styles::MegatoyCol::TextMuted));
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", title);
  }
  return pressed;
}

/// The switches for the panels along the bottom, from `x`: the waveform,
/// then the two that share the place beside it.
void panel_switches(PreferenceManager::UIPreferences &prefs, float x) {
  const float step = ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.x;
  if (panel_switch("##waveform_switch", WAVEFORM_ICON, WAVEFORM_TITLE,
                   prefs.show_waveform, x)) {
    prefs.show_waveform = !prefs.show_waveform;
  }
  x += step;
  if (panel_switch("##patch_lab_switch", PATCH_LAB_ICON, PATCH_LAB_TITLE,
                   prefs.show_patch_lab, x)) {
    toggle_shared_footer_panel(prefs, prefs.show_patch_lab);
  }
  x += step;
  if (panel_switch("##soft_keyboard_switch", SOFT_KEYBOARD_ICON,
                   SOFT_KEYBOARD_TITLE, prefs.show_midi_keyboard, x)) {
    toggle_shared_footer_panel(prefs, prefs.show_midi_keyboard);
  }
}

} // namespace

void toggle_shared_footer_panel(PreferenceManager::UIPreferences &prefs,
                                bool &panel) {
  panel = !panel;
  if (!panel) {
    return;
  }
  bool &other = &panel == &prefs.show_patch_lab ? prefs.show_midi_keyboard
                                                : prefs.show_patch_lab;
  other = false;
}

void render_footer_bar(FooterBarContext &context) {
  const ImGuiStyle &style = ImGui::GetStyle();
  const float height = ImGui::GetFrameHeight() + ui::scale::px(kBarPadding);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  // The header's colour, as over the editors' tabs.
  ImGui::PushStyleColor(ImGuiCol_WindowBg,
                        ImGui::GetStyleColorVec4(ImGuiCol_TitleBg));
  const bool open = ImGui::BeginViewportSideBar(
      "##footer_bar", ImGui::GetMainViewport(), ImGuiDir_Down, height,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
          ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking |
          ImGuiWindowFlags_NoNavFocus);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
  if (open) {
    ImGuiWindow *bar = ImGui::GetCurrentWindow();
    auto &session = context.patch_session;
    auto &playback = session.playback();

    // From the right: the load graph, the operators, the LFO.
    const float spacing = style.ItemSpacing.x;
    const float meter_width = ui::scale::px(kLoadGraphWidth);
    const float meter_x = bar->Pos.x + bar->Size.x - style.WindowPadding.x -
                          meter_width;
    const float operators_width =
        button_width(ImGui::CalcTextSize(kOperatorLabel).x);
    const float operators_x = meter_x - spacing - operators_width;
    const float lfo_width =
        button_width(std::max(ImGui::CalcTextSize("LFO On").x,
                              ImGui::CalcTextSize("LFO Off").x));
    const float lfo_x = operators_x - spacing - lfo_width;

    panel_switches(context.ui_prefs, bar->Pos.x + style.WindowPadding.x);
    lfo_button(playback, lfo_x, lfo_width);
    operator_button(playback.operator_enable,
                    session.current_patch().instrument.algorithm, operators_x,
                    operators_width);
    load_meter(context, meter_x, meter_width);
  }
  ImGui::End();
}

} // namespace ui
