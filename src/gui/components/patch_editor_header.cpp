#include "patch_editor_header.hpp"

#include "app/document_actions.hpp"
#include "app/save_actions.hpp"
#include "app/services.hpp"
#include "gui/components/instrument_icon_picker.hpp"
#include "gui/components/named_slider.hpp"
#include "gui/components/preview/algorithm_preview.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "operator_editor.hpp"
#include "patches/instrument_icons.hpp"
#include "patches/save_controls.hpp"
#include "star_rating.hpp"

#include <algorithm>
#include <imgui.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ui {
namespace {

/// What the header's metadata asks to write, once it is drawn.
struct MetadataEdit {
  std::optional<std::string> icon;
  std::optional<int> rating;
};

/// The header's icon against the text, filling the header's three rows.
constexpr float kHeaderIconScale = 3.0f;

/**
 * The patch's instrument icon, large, at the start of the header. A button
 * that picks another for a patch the browser lists in a folder that keeps
 * metadata.
 */
void render_header_icon(const patches::PatchEntry *entry, bool editable,
                        float size, MetadataEdit &edit) {
  const std::string icon(patches::icon_of(entry));
  const ImGuiID popup_id = ImGui::GetID("##icon_picker");
  if (editable) {
    // No fill at rest: the icon stands alone until the pointer is over it.
    ImGui::PushStyleColor(ImGuiCol_Button, IM_COL32(0, 0, 0, 0));
    if (ImGui::Button("##icon", ImVec2(size, size))) {
      ImGui::OpenPopupEx(popup_id);
    }
    ImGui::PopStyleColor();
  } else {
    ImGui::Dummy(ImVec2(size, size));
  }
  draw_instrument_icon(icon, ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                       kHeaderIconScale);
  // Framed as the algorithm diagram is.
  ImGui::GetWindowDrawList()->AddRect(
      ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
      styles::color_u32(styles::MegatoyCol::PreviewBorder));
  if (!editable) {
    return;
  }
  if (patches::instrument_icons::known(icon)) {
    ImGui::SetItemTooltip(
        "Icon: %s", patches::instrument_icons::display_name(icon).c_str());
  } else {
    ImGui::SetItemTooltip("Icon");
  }
  if (auto picked = instrument_icon_popup(popup_id, icon);
      picked && *picked != icon) {
    edit.icon = std::move(picked);
  }
}

/// The rating, written once let go as the browser's star filter is.
void render_header_rating(const patches::PatchEntry &entry, DocumentUi &ui,
                          MetadataEdit &edit) {
  int rating = ui.pending_rating.value_or(
      entry.metadata ? entry.metadata->star_rating : 0);
  if (star_rating_slider("##rating", rating, "Rating")) {
    ui.pending_rating = rating;
  }
  if (ImGui::IsItemDeactivated() && ui.pending_rating) {
    edit.rating = *ui.pending_rating;
    ui.pending_rating.reset();
  }
}

/// An icon-only button for Undo or Redo, square, faint when there is nothing
/// to take back or do again. Named in full by its tooltip. True when pressed.
bool render_history_button(const char *id, const char *icon, bool enabled,
                           const std::string &label) {
  ImGui::BeginDisabled(!enabled);
  const std::string text = std::string(icon) + id;
  const float side = ImGui::GetFrameHeight();
  const bool pressed = ImGui::Button(text.c_str(), ImVec2(side, side));
  ImGui::EndDisabled();
  if (enabled && ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", label.c_str());
  }
  return pressed;
}

/// Undo and Redo of the document the editor shows, 1 px apart.
void render_history_buttons(const DrawnDocument &drawn) {
  const auto document = drawn.document.id();
  const auto &history = drawn.ctx.services.histories[document];
  const auto named = [](const char *action, std::string_view change) {
    return change.empty() ? std::string(action)
                          : std::string(action) + " " + std::string(change);
  };
  ImGui::SameLine();
  if (render_history_button("##undo", ICON_MEGATOY_UNDO, history.can_undo(),
                            named("Undo", history.undo_label()))) {
    app::undo(drawn.ctx, document);
  }
  ImGui::SameLine(0.0f, ui::scale::px(1.0f));
  if (render_history_button("##redo", ICON_MEGATOY_REDO, history.can_redo(),
                            named("Redo", history.redo_label()))) {
    app::redo(drawn.ctx, document);
  }
}

/// Save, and Save As... where it is offered, as one row, with Undo and Redo
/// after them.
void render_save_buttons(const DrawnDocument &drawn,
                         const patches::SaveControls &controls) {
  auto &ctx = drawn.ctx;
  const auto pressed = [&](const char *label) {
    if (!ImGui::Button(label)) {
      return false;
    }
    app::activate_document(ctx, drawn.document.id());
    return true;
  };
  const auto save_as = [&ctx] {
    ctx.state.save_as_state.requested = true;
    ctx.view.save_as_menu.clicked =
        ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y);
  };

  ImGui::BeginDisabled(!controls.save_enabled);
  if (pressed(controls.save_label)) {
    if (controls.saves_in_place) {
      app::save_in_place(ctx.services.patch_session);
    } else {
      save_as();
    }
  }
  ImGui::EndDisabled();
  // A press on a disabled Save hides what it tells.
  if (!controls.save_tooltip.empty() &&
      ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) &&
      (controls.save_enabled || !ImGui::IsAnyItemActive())) {
    ImGui::SetTooltip("%s", controls.save_tooltip.c_str());
  }

  if (controls.show_save_as) {
    ImGui::SameLine();
    if (pressed("Save As...")) {
      save_as();
    }
  }
  render_history_buttons(drawn);
}

/// The names of the LFO's sliders and of the Algorithm slider, in full or as
/// AMS, FMS and ALG.
struct LfoNames {
  const char *ams;
  const char *fms;
  const char *algorithm;
  bool short_names;
};
constexpr LfoNames kLfoFullNames{"Amplitude Modulation Sensitivity",
                                 "Frequency Modulation Sensitivity",
                                 "Algorithm", false};
constexpr LfoNames kLfoShortNames{"AMS", "FMS", "ALG", true};

/// The narrowest the algorithm diagram is drawn, where the names are short.
constexpr float kMinAlgorithmDiagramWidth = 112.0f;

/// How far each sensitivity moves the sound: the volume only down from where
/// it stands, the pitch either way.
constexpr const char *kAmsDepths[] = {"0 dB", "-1.4 dB", "-5.9 dB", "-11.8 dB"};
constexpr const char *kFmsDepths[] = {"0 cent",   "±3.4 cent", "±6.7 cent",
                                      "±10 cent", "±14 cent",  "±20 cent",
                                      "±40 cent", "±80 cent"};

/// The width each of the LFO's two sliders needs for its name and its
/// widest depth.
float lfo_fit_width(const LfoNames &names) {
  return std::max(named_slider_fit_width(names.ams, "-11.8 dB"),
                  named_slider_fit_width(names.fms, "±80 cent"));
}

/// The names in full where `room` is at least `full_needs`, short otherwise.
const LfoNames &names_fitting(float room, float full_needs) {
  return room >= full_needs ? kLfoFullNames : kLfoShortNames;
}

/// The algorithm diagram's width, which the Algorithm slider below it takes
/// too, wide enough for its name.
float algorithm_width(const LfoNames &names) {
  return std::max(names.short_names ? ui::scale::px(kMinAlgorithmDiagramWidth)
                                    : hslider_width(),
                  named_slider_fit_width(names.algorithm, "0"));
}

/// The algorithm diagram over the Algorithm slider, `height` tall together,
/// no wider than the room left.
void render_algorithm(const DrawnDocument &drawn, const LfoNames &names,
                      float height) {
  auto &instrument = drawn.document.patch().instrument;
  const float width =
      std::min(algorithm_width(names), ImGui::GetContentRegionAvail().x);
  const float slider_height =
      ImGui::GetFrameHeight() + ImGui::GetStyle().ItemSpacing.y;
  ImGui::BeginGroup();
  algorithm_diagram(instrument.algorithm,
                    ImVec2(width, std::max(height - slider_height, 0.0f)));
  ImGui::SetNextItemWidth(width);
  register_slider(drawn, names.algorithm, instrument.algorithm, 7,
                  kLfoFullNames.algorithm, "instrument.algorithm");
  if (names.short_names) {
    ImGui::SetItemTooltip("%s", kLfoFullNames.algorithm);
  }
  ImGui::EndGroup();
}

/**
 * The LFO's two sensitivities, `width` wide each, side by side or one above
 * the other.
 */
void render_lfo_sliders(const DrawnDocument &drawn, const LfoNames &names,
                        float width, bool beside) {
  // The sensitivities do nothing while the LFO is off, which is said by the
  // one being touched. A short name is told in full there too. The LFO's
  // switch and rate are how the patch is played, set from the menu bar.
  const bool lfo_on = drawn.ctx.services.patch_session.playback().lfo_enable;
  const auto slider = [&](const char *name, const char *full_name,
                          uint8_t &value, auto &depths, const char *merge_key) {
    const int maximum = static_cast<int>(std::size(depths)) - 1;
    register_slider(drawn, name, value, maximum, full_name, merge_key,
                    depths[std::min<int>(value, maximum)]);
    const bool hovered = ImGui::IsItemHovered();
    if (!lfo_on && (hovered || ImGui::IsItemActive())) {
      ImGui::SetTooltip("%s%sThe LFO is off. Turn it on from the LFO menu.",
                        names.short_names ? full_name : "",
                        names.short_names ? "\n" : "");
    } else if (names.short_names && hovered) {
      ImGui::SetTooltip("%s", full_name);
    }
  };

  auto &channel = drawn.document.patch().channel;
  ImGui::PushItemWidth(width);
  slider(names.ams, kLfoFullNames.ams, channel.amplitude_modulation_sensitivity,
         kAmsDepths, "channel.am_sensitivity");
  if (beside) {
    ImGui::SameLine();
  }
  slider(names.fms, kLfoFullNames.fms, channel.frequency_modulation_sensitivity,
         kFmsDepths, "channel.fm_sensitivity");
  ImGui::PopItemWidth();
}

/// The path where the patch is kept, from `min`, `width` wide: cut short
/// where it is longer, and then told in full under the pointer.
void render_header_path(const std::string &path, float width) {
  const ImVec2 path_min = ImGui::GetCursorScreenPos();
  const ImVec2 path_max(path_min.x + std::max(width, 0.0f),
                        path_min.y + ImGui::GetTextLineHeight());
  ImGui::PushStyleColor(ImGuiCol_Text,
                        styles::color(styles::MegatoyCol::TextMuted));
  ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), path_min, path_max,
                            path_max.x, path.c_str(), nullptr, nullptr);
  ImGui::PopStyleColor();
  ImGui::Dummy(ImVec2(path_max.x - path_min.x, ImGui::GetTextLineHeight()));
  if (ImGui::CalcTextSize(path.c_str()).x > path_max.x - path_min.x) {
    ImGui::SetItemTooltip("%s", path.c_str());
  }
}

} // namespace

void render_document_header(const DrawnDocument &drawn, bool is_active) {
  auto &ctx = drawn.ctx;
  auto &patch_session = ctx.services.patch_session;
  const auto &document = drawn.document;
  const ImGuiStyle &style = ImGui::GetStyle();
  const float spacing = style.ItemSpacing.x;
  const auto *entry = patch_session.document_entry(document);
  const bool editable =
      entry != nullptr && patch_session.repository().can_edit_metadata(*entry);

  const float row = ImGui::GetFrameHeight() + style.ItemSpacing.y;
  const float height = row * 3.0f - style.ItemSpacing.y;
  const float top = ImGui::GetCursorPosY();
  MetadataEdit edit;
  render_header_icon(entry, editable, height, edit);

  ImGui::SameLine();
  const float left = ImGui::GetCursorPosX();
  const float right = left + ImGui::GetContentRegionAvail().x;
  const auto controls = patches::save_controls(patch_session, document);
  render_save_buttons(drawn, controls);
  const float buttons_end =
      ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX();

  // Wide while the rows beside the icon keep what the buttons, the stars and
  // the two sliders need beside the algorithm; the algorithm in full while
  // some room is left over for the path.
  const float lfo_least = lfo_fit_width(kLfoShortNames) * 2.0f + spacing;
  const float taken = std::max(
      {buttons_end - left, editable ? star_rating_width() : 0.0f, lfo_least});
  const float room = right - left - spacing;
  const LfoNames *algorithm_names = nullptr;
  if (room >= taken + algorithm_width(kLfoFullNames) &&
      room >= buttons_end - left + ui::scale::px(120.0f) +
                  algorithm_width(kLfoFullNames)) {
    algorithm_names = &kLfoFullNames;
  } else if (room >= taken + algorithm_width(kLfoShortNames)) {
    algorithm_names = &kLfoShortNames;
  }
  const bool wide = algorithm_names != nullptr;
  const float rows_right =
      wide ? right - algorithm_width(*algorithm_names) - spacing : right;

  const std::string path = patch_session.path_label(document.source().file);
  if (wide) {
    ImGui::SetCursorPos(
        ImVec2(buttons_end + spacing, top + style.FramePadding.y));
    render_header_path(path, rows_right - (buttons_end + spacing));
  } else {
    ImGui::SetCursorPos(ImVec2(left, top + row + style.FramePadding.y));
    render_header_path(path, right - left);
  }

  if (editable) {
    ImGui::SetCursorPos(ImVec2(left, top + row * (wide ? 1.0f : 2.0f)));
    render_header_rating(*entry, drawn.ui, edit);
  }

  if (wide) {
    // Named in full while both fit so.
    const float half = (rows_right - left - spacing) * 0.5f;
    const LfoNames &names = names_fitting(half, lfo_fit_width(kLfoFullNames));
    // Against the algorithm, at the right of the rows.
    const float width =
        std::min(half, std::max(hslider_width(), lfo_fit_width(kLfoFullNames)));
    ImGui::SetCursorPos(
        ImVec2(rows_right - width * 2.0f - spacing, top + row * 2.0f));
    render_lfo_sliders(drawn, names, width, true);
    ImGui::SetCursorPos(ImVec2(right - algorithm_width(*algorithm_names), top));
    render_algorithm(drawn, *algorithm_names, height);
  }
  ImGui::SetCursorPos(ImVec2(left, top));
  ImGui::Dummy(ImVec2(0.0f, height));

  if (!wide) {
    // The sensitivities at the left take what the algorithm leaves them,
    // the algorithm in full while they keep their short names.
    const float available = ImGui::GetContentRegionAvail().x;
    const float least = lfo_fit_width(kLfoShortNames);
    const LfoNames &alg_names = names_fitting(available - spacing - least,
                                              algorithm_width(kLfoFullNames));
    const float column = available - spacing - algorithm_width(alg_names);
    if (column >= least) {
      const float column_top = ImGui::GetCursorPosY();
      const float column_left = ImGui::GetCursorPosX();
      const LfoNames &names =
          names_fitting(column, lfo_fit_width(kLfoFullNames));
      // Level with the algorithm's foot: FMS beside its slider.
      ImGui::SetCursorPos(ImVec2(column_left, column_top + height - row * 2.0f +
                                                  style.ItemSpacing.y));
      ImGui::BeginGroup();
      render_lfo_sliders(drawn, names, column, false);
      ImGui::EndGroup();
      ImGui::SetCursorPos(ImVec2(column_left + column + spacing, column_top));
      render_algorithm(drawn, alg_names, height);
    } else {
      render_lfo_sliders(drawn, kLfoShortNames, available, false);
      render_algorithm(drawn, kLfoShortNames, height);
    }
  }

  // Written once the header is drawn: a write rebuilds the browser's tree,
  // and `entry` with it.
  if (edit.icon) {
    patch_session.set_entry_icon(*entry, *edit.icon);
  } else if (edit.rating) {
    patch_session.set_entry_rating(*entry, *edit.rating);
  }

  // Render popups in the same window/ID stack as the actions that open them.
  // They act on the active document, so only its window holds them.
  if (is_active) {
    render_save_export_popups(patch_session, ctx.state.save_as_state,
                              ctx.view.save_as_menu);
  }
}

} // namespace ui
