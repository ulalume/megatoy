#include "operator_editor.hpp"
#include "app/document_actions.hpp"
#include "app/operator_commands.hpp"
#include "app/services.hpp"
#include "envelope_image.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/named_slider.hpp"
#include "gui/components/operator_commands.hpp"
#include "gui/components/preview/ssg_preview.hpp"
#include "gui/envelope/envelope_handles.hpp"
#include "gui/scroll_reveal.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "patch_editor.hpp"
#include "ym2612/envelope_curve.hpp"
#include "ym2612/operator_edit.hpp"
#include "ym2612/types.hpp"
#include <algorithm>
#include <cmath>
#include <imgui.h>
// MarkItemEdited(): an invisible button is not a widget ImGui counts as
// editable, and the undo step a drag opens is closed on that count.
#include <imgui_internal.h>
#include <iterator>
#include <optional>
#include <string>
#include <utility>

namespace ui {
namespace {

using ym2612::field_index;

// Room between an operator's border and its contents.
float frame_padding() { return ui::scale::px(8.0f); }
// Clearance either side of the header where the top border breaks for it.
float header_gap() { return ui::scale::px(4.0f); }

ym2612::MultiEditMode multi_edit_mode(const UIPreferences &prefs) {
  return prefs.multi_operator_edit_absolute ? ym2612::MultiEditMode::Absolute
                                            : ym2612::MultiEditMode::Relative;
}

/// Clicking replaces the selection; shift toggles, so a mis-picked operator
/// can come back out of what a paste is about to overwrite.
void note_operator_click(app::OperatorSelection &selection, int slot) {
  if (ImGui::GetIO().KeyShift) {
    selection.toggle_extend(slot);
  } else {
    selection.select_only(slot);
  }
}

/**
 * Editing keeps the group and only moves the lead; editing outside the
 * selection collapses onto it. Shift extends rather than toggles -- a
 * shift-drag must not drop the operator under the cursor mid-drag.
 */
void note_operator_edit(app::OperatorSelection &selection, int slot) {
  if (ImGui::GetIO().KeyShift) {
    selection.extend(slot);
  } else {
    selection.touch(slot);
  }
}

/// The frame's border by state. Hover only shows on unselected operators,
/// where it advertises the click.
ImU32 operator_frame_color(bool selected, bool is_primary, bool hovered) {
  using styles::MegatoyCol;
  return styles::color_u32(is_primary ? MegatoyCol::OperatorBorderPrimary
                           : selected ? MegatoyCol::OperatorBorderSelected
                           : hovered  ? MegatoyCol::OperatorBorderHovered
                                      : MegatoyCol::OperatorBorder);
}

/// The frame, rounded as the tabs are, its top border broken for the header
/// from `gap_from_x` to `gap_to_x`. Inset half a pixel, as AddRect does, or
/// the line blurs over two.
void draw_operator_frame(const ImVec2 &min, const ImVec2 &max, float gap_from_x,
                         float gap_to_x, ImU32 color) {
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  const float left = min.x + 0.5f;
  const float top = min.y + 0.5f;
  const float right = max.x - 0.5f;
  const float bottom = max.y - 0.5f;
  const float r = std::min(ImGui::GetStyle().TabRounding,
                           std::min(right - left, bottom - top) * 0.5f);

  // From the header's right end round the frame to its left end.
  draw_list->PathLineTo(ImVec2(std::clamp(gap_to_x, left + r, right - r), top));
  draw_list->PathArcToFast(ImVec2(right - r, top + r), r, 9, 12);
  draw_list->PathArcToFast(ImVec2(right - r, bottom - r), r, 0, 3);
  draw_list->PathArcToFast(ImVec2(left + r, bottom - r), r, 3, 6);
  draw_list->PathArcToFast(ImVec2(left + r, top + r), r, 6, 9);
  draw_list->PathLineTo(
      ImVec2(std::clamp(gap_from_x, left + r, right - r), top));
  draw_list->PathStroke(color, ImDrawFlags_None, 1.0f);
}

struct FieldLabels {
  /// The slider's name and ID.
  const char *slider;
  const char *name;
  /// Undo merge key.
  const char *key;
};

/// By ym2612::OperatorField.
constexpr FieldLabels kFieldLabels[] = {
    {"TL##Total Level", "Total Level", "total_level"},
    {"AR##Attack Rate", "Attack Rate", "attack_rate"},
    {"DR##Decay Rate", "Decay Rate", "decay_rate"},
    {"SL##Sustain Level", "Sustain Level", "sustain_level"},
    {"SR##Sustain Rate", "Sustain Rate", "sustain_rate"},
    {"RR##Release Rate", "Release Rate", "release_rate"},
    {"Key Scale", "Key Scale", "key_scale"},
    {"Multiple", "Multiple", "multiple"},
    {"Detune", "Detune", "detune"},
    {"SSG EG Type", "SSG EG Type", "ssg_type"},
};
static_assert(std::size(kFieldLabels) == ym2612::operator_fields.size());

std::string history_key(int slot, const char *suffix) {
  return "instrument.op" + std::to_string(slot) + "." + suffix;
}

/// "OP1 Total Level", or "OP1, OP3 Total Level" with several selected, so
/// the Edit menu's "Undo ..." says how far the change reached.
std::string history_label(const app::OperatorSelection &selection, int slot,
                          const char *name) {
  const std::string who = selection.contains(slot) && selection.count() > 1
                              ? app::operator_selection_label(selection)
                              : app::operator_slot_label(slot);
  return who + " " + name;
}

/// One operator parameter, spread across the selection as one undo step. The
/// envelope's are vertical sliders, named in full by their tooltips.
void operator_slider(const DrawnDocument &drawn, int slot,
                     ym2612::OperatorField field,
                     const char *value_format = "%d") {
  auto &selection = drawn.operators.selection;
  auto &instrument = drawn.document.patch().instrument;
  const std::size_t index = ym2612::field_index(field);
  const FieldLabels &labels = kFieldLabels[index];
  const int maximum = ym2612::operator_field_maximum(field);
  int value =
      ym2612::read_operator_field(ym2612::operator_at(instrument, slot), field);

  bool changed = false;
  if (index < ym2612::envelope_field_count) {
    // The handle on the graph and the slider set the same register, so pointing
    // at either shows on both -- as does pointing at the same field on another
    // selected operator, which the change spreads to.
    auto &state = drawn.ui.envelope_states[slot];
    push_lit_frame(std::max(state.handles[index], state.echoed[index]));
    changed =
        named_vslider_int(labels.slider, vslider_size(), &value, maximum, 0);
    ImGui::PopStyleColor();
    state.own[index] = last_item_state();
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", labels.name);
    }
  } else {
    changed = named_slider_int(labels.slider, &value, 0, maximum, value_format);
  }

  // Order matters on the frame a drag starts: the selection settles, then
  // the baseline is captured, and only then is the new value written.
  if (ImGui::IsItemActivated()) {
    note_operator_edit(selection, slot);
    ym2612::capture_operator_baseline(drawn.operators.baseline, instrument,
                                      field, slot);
  }

  track_patch_history(drawn, history_label(selection, slot, labels.name),
                      history_key(slot, labels.key));

  if (changed) {
    ym2612::apply_operator_field_edit(
        instrument, selection.selected, drawn.operators.baseline, field, slot,
        value, multi_edit_mode(drawn.ctx.state.prefs));
  }
  if (ImGui::IsItemDeactivated()) {
    drawn.operators.baseline.clear();
  }
}

struct HandleSpec {
  ui::envelope::HandleIndex handle;
  const char *name;
  /// Also the button's ID, which lives in the graph's own window and so
  /// cannot collide with the slider's.
  const char *key;
  /// What it drags across and down, both one undo step; the same twice for a
  /// handle of one.
  ym2612::OperatorField fields[2];
};

/// In the order the parameters they stand for run.
constexpr HandleSpec kHandleSpecs[] = {
    {ui::envelope::kAttackHandle,
     "Attack Peak",
     "attack_peak",
     {ym2612::OperatorField::AttackRate, ym2612::OperatorField::TotalLevel}},
    {ui::envelope::kDecayHandle,
     "Decay Knee",
     "decay_knee",
     {ym2612::OperatorField::DecayRate, ym2612::OperatorField::SustainLevel}},
    {ui::envelope::kSustainHandle,
     "Sustain Rate",
     "sustain_rate",
     {ym2612::OperatorField::SustainRate, ym2612::OperatorField::SustainRate}},
    {ui::envelope::kReleaseHandle,
     "Release Rate",
     "release_rate",
     {ym2612::OperatorField::ReleaseRate, ym2612::OperatorField::ReleaseRate}},
};

/// What a drag remembers between frames. ImGui has one active item, so there
/// is one of these however many graphs are on screen.
struct HandleDrag {
  ImGuiID id = 0;
  ImVec2 grab_mouse;
  /// The handle and the plot it stood on, as they were when it was grabbed.
  ui::envelope::HandleGrab grab;
  /// By the handle's fields.
  ym2612::OperatorEditBaseline baselines[2];
};

HandleDrag &handle_drag() {
  static HandleDrag drag;
  return drag;
}

/// One field of a drag, written the way a slider writes it: spread across the
/// selection from the baseline taken on the grab.
void write_handle_value(const DrawnDocument &drawn, int slot,
                        ym2612::OperatorField field,
                        const ym2612::OperatorEditBaseline &baseline,
                        int value) {
  auto &instrument = drawn.document.patch().instrument;
  const auto &op = ym2612::operator_at(instrument, slot);
  if (value == ym2612::read_operator_field(op, field)) {
    return;
  }
  ym2612::apply_operator_field_edit(
      instrument, drawn.operators.selection.selected, baseline, field, slot,
      value, multi_edit_mode(drawn.ctx.state.prefs));
  ImGui::MarkItemEdited(ImGui::GetItemID());
}

/**
 * One handle: the invisible button on it, the drag measured from where it was
 * grabbed, and the same write path a slider takes -- so a drag spreads across
 * the selection and comes back in one undo step like any other edit. How it is
 * touched, or nothing while it is not on the graph.
 */
std::optional<SliderState>
operator_handle(const DrawnDocument &drawn, int slot,
                const ui::envelope::EnvelopeHandles &handles,
                const HandleSpec &spec, ui::envelope::HandleIndex nearest) {
  const ui::envelope::EnvelopeHandle &item = handles.items[spec.handle];
  const ImGuiID id = ImGui::GetID(spec.key);
  // A handle whose own rule has stopped showing it keeps its button while it
  // is the one being dragged: the drag is the pointer's until it is let go.
  const bool held = ImGui::GetActiveID() == id;
  if (!item.shown && !held) {
    return std::nullopt;
  }
  // Only the handle the pointer is nearest gets a button, so two that share a
  // grab box do not decide it between them by the order they are offered in.
  if (!held && spec.handle != nearest) {
    return SliderState::None;
  }

  auto &selection = drawn.operators.selection;
  auto &instrument = drawn.document.patch().instrument;
  HandleDrag &drag = handle_drag();
  const ui::envelope::PlotArea &plot = handles.plot;
  const float grab = handles.metrics.grab;
  // The box stays inside the plot: half of one hanging over the edge is half
  // a box that cannot be clicked, and it would leave the graph's own window
  // with something to scroll.
  const ImVec2 corner(std::min(std::max(item.pos.x - grab, plot.min.x),
                               plot.max.x - grab * 2.0f),
                      std::min(std::max(item.pos.y - grab, plot.min.y),
                               plot.max.y - grab * 2.0f));
  ImGui::SetCursorScreenPos(corner);
  ImGui::InvisibleButton(spec.key, ImVec2(grab * 2.0f, grab * 2.0f));

  // The order a slider keeps on the frame a drag starts: the selection
  // settles, then the baselines, and only then is anything written.
  if (ImGui::IsItemActivated()) {
    note_operator_edit(selection, slot);
    drag = HandleDrag{};
    drag.id = id;
    drag.grab_mouse = ImGui::GetIO().MousePos;
    drag.grab = ui::envelope::grab_handle(handles, spec.handle);
    for (int i = 0; i < 2; ++i) {
      ym2612::capture_operator_baseline(drag.baselines[i], instrument,
                                        spec.fields[i], slot);
    }
  }

  track_patch_history(drawn, history_label(selection, slot, spec.name),
                      history_key(slot, spec.key));

  if (ImGui::IsItemActive() && drag.id == id) {
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    // Measured from the grab, so a pointer that has not moved asks for the
    // value the handle is already at -- and nothing is written for it.
    const ui::envelope::Point moved{mouse.x - drag.grab_mouse.x,
                                    mouse.y - drag.grab_mouse.y};
    const ui::envelope::HandleEdit edit = ui::envelope::drag_handle(
        drag.grab,
        ym2612::to_operator_params(ym2612::operator_at(instrument, slot)),
        ym2612::reference_pitch(), moved);
    // In the order they were answered in: a knee's level settles before the
    // rate that is measured to it.
    for (int i = 0; i < edit.count; ++i) {
      const ym2612::OperatorField field =
          ui::envelope::field_of(edit.writes[i].field);
      write_handle_value(drawn, slot, field,
                         drag.baselines[field == spec.fields[0] ? 0 : 1],
                         edit.writes[i].value);
    }
  }
  if (ImGui::IsItemDeactivated()) {
    drag = HandleDrag{};
  }

  // Both of a handle's parameters light up together: they are the two halves
  // of the one point being pointed at.
  const SliderState lit = last_item_state();
  for (const auto field : spec.fields) {
    auto &shown = drawn.ui.envelope_states[slot].handles[field_index(field)];
    shown = std::max(shown, lit);
  }
  return lit;
}

/// The handles on one graph, each lit as the sliders for what it sets are, on
/// this operator or another selected one.
void render_envelope_handles(const DrawnDocument &drawn, int slot,
                             const ui::envelope::EnvelopeHandles &handles) {
  auto &state = drawn.ui.envelope_states[slot];
  state.handles = {};
  state.handle_active = false;
  constexpr size_t count = std::size(kHandleSpecs);
  const ui::envelope::HandleIndex nearest = ui::envelope::nearest_handle(
      handles, ui::envelope::to_point(ImGui::GetIO().MousePos));
  std::optional<SliderState> touched[count];
  for (size_t i = 0; i < count; ++i) {
    touched[i] =
        operator_handle(drawn, slot, handles, kHandleSpecs[i], nearest);
  }

  // Back to front, so two that stand close together are drawn in the order
  // the parameters run rather than the other way about.
  for (size_t i = count; i-- > 0;) {
    if (!touched[i]) {
      continue;
    }
    SliderState lit = *touched[i];
    state.handle_active |= lit == SliderState::Active;
    for (const auto field : kHandleSpecs[i].fields) {
      lit = std::max({lit, state.own[field_index(field)],
                      state.echoed[field_index(field)]});
    }
    draw_envelope_handle(handles, kHandleSpecs[i].handle, lit);
  }
}

/**
 * A per-operator flag. Booleans have no delta, so spreading one is absolute
 * in both modes.
 */
void operator_checkbox(const DrawnDocument &drawn, int slot, const char *id,
                       const char *name, bool ym2612::OperatorSettings::*flag) {
  auto &selection = drawn.operators.selection;
  auto &instrument = drawn.document.patch().instrument;
  bool value = ym2612::operator_at(instrument, slot).*flag;
  const bool changed = ImGui::Checkbox(id, &value);
  if (ImGui::IsItemActivated()) {
    note_operator_edit(selection, slot);
  }
  // Not track_patch_history(): a checkbox writes on the frame it is released,
  // so the step has to close after that. No merge key: two toggles are two
  // steps.
  if (changed) {
    app::begin_change(drawn.ctx, drawn.document.id(),
                      history_label(selection, slot, name), {});
    ym2612::apply_operator_flag_edit(instrument, selection.selected, flag,
                                     value);
    app::commit_change(drawn.ctx);
  }
}

constexpr const char *kOperatorPayload = "MEGATOY_OPERATOR";

/// An operator being dragged, and the document it belongs to: it is only
/// dropped onto the operators of that same document.
struct OperatorPayload {
  patches::DocumentId document;
  int slot;
};

struct OperatorHeader {
  /// Where the frame's top border can pick up again.
  float end_x;
  /// The name takes clicks for dragging, so it reports them to select with.
  bool name_clicked;
};

/// Inside an open drag source: what is carried and the tooltip that follows
/// the pointer.
void carry_operator(patches::DocumentId document, int slot) {
  const OperatorPayload payload{document, slot};
  ImGui::SetDragDropPayload(kOperatorPayload, &payload, sizeof(payload));
  ImGui::TextUnformatted(app::operator_slot_label(slot).c_str());
  ImGui::TextDisabled(ImGui::GetIO().ConfigMacOSXBehaviors
                          ? "Drop to swap, Option to copy"
                          : "Drop to swap, Alt to copy");
  ImGui::TextDisabled("Onto another patch: copy");
}

/// The operator's name drags it onto another operator. So does the frame's
/// background (see drag_from_background); the sliders and the envelope graph
/// keep drags of their own.
bool operator_name_drag_source(patches::DocumentId document, int slot) {
  if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
    const bool hovered = ImGui::IsItemHovered();
    if (hovered) {
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    return hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
  }
  carry_operator(document, slot);
  ImGui::EndDragDropSource();
  return false;
}

/// A press on the frame's own background, once the pointer moves, drags the
/// operator. The envelope graph is a child window, so a press there is not
/// on the frame itself.
void drag_from_background(DocumentUi &ui, patches::DocumentId document,
                          int slot, bool pressed_on_background) {
  if (pressed_on_background &&
      GImGui->HoveredWindow == ImGui::GetCurrentWindow()) {
    ui.background_press_slot = slot;
  }
  if (ui.background_press_slot != slot) {
    return;
  }
  if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    ui.background_press_slot = -1;
    return;
  }
  if (ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
      ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceExtern)) {
    carry_operator(document, slot);
    ImGui::EndDragDropSource();
  }
}

/// Whether the left button moved far enough while down to count as a drag.
bool was_dragged() {
  const float threshold = ImGui::GetIO().MouseDragThreshold;
  return ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] >=
         threshold * threshold;
}

/// The operator's name, sitting in the frame's top border.
OperatorHeader render_operator_header(patches::DocumentId document, int slot,
                                      const ImVec2 &header_min) {
  ImGui::SetCursorScreenPos(header_min);
  ImGui::BeginGroup();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(app::operator_slot_label(slot).c_str());
  const bool name_clicked = operator_name_drag_source(document, slot);
  ImGui::EndGroup();
  return {ImGui::GetItemRectMax().x, name_clicked};
}

/// The whole frame takes an operator dropped from another one, copied rather
/// than swapped while Option/Alt is held. True while one is held over it, for
/// the frame's own border to show instead of ImGui's rectangle.
bool operator_drop_target(const DrawnDocument &drawn, int slot,
                          const ImVec2 &min, const ImVec2 &max) {
  const ImGuiPayload *pending = ImGui::GetDragDropPayload();
  if (pending == nullptr || !pending->IsDataType(kOperatorPayload)) {
    return false;
  }
  const auto dragged = *static_cast<const OperatorPayload *>(pending->Data);
  const bool from_other_patch = dragged.document != drawn.document.id();
  const auto *source_document =
      from_other_patch
          ? drawn.ctx.services.patch_session.find_document(dragged.document)
          : nullptr;
  if (from_other_patch ? source_document == nullptr : dragged.slot == slot) {
    return false;
  }
  if (!ImGui::BeginDragDropTargetCustom(ImRect(min, max),
                                        ImGui::GetID("##operator_drop"))) {
    return false;
  }
  const ImGuiPayload *payload = ImGui::AcceptDragDropPayload(
      kOperatorPayload, ImGuiDragDropFlags_AcceptBeforeDelivery |
                            ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
  const bool receiving = payload != nullptr && payload->IsPreview();
  if (payload != nullptr && payload->IsDelivery()) {
    app::drop_operator(
        drawn.ctx, from_other_patch ? *source_document : drawn.document,
        dragged.slot, drawn.document, slot, ImGui::GetIO().KeyAlt);
    // The change happened here, so the keys (Undo among them) follow it.
    ImGui::SetWindowFocus();
  }
  ImGui::EndDragDropTarget();
  return receiving;
}

/**
 * TL and the five rate sliders under the graph, hslider_width() across. The
 * graph above is wider than this, and the sliders deliberately do not follow
 * it -- widening them would claim they share the graph's axis.
 */
void render_envelope_sliders(const DrawnDocument &drawn, int slot) {
  ImGui::BeginGroup();
  for (std::size_t i = 0; i < ym2612::envelope_field_count; ++i) {
    if (i > 0) {
      ImGui::SameLine(0.0f, vslider_gap());
    }
    operator_slider(drawn, slot, static_cast<ym2612::OperatorField>(i));
  }
  ImGui::EndGroup();
}

/// Draws the graph alone, without its handles, where the operator is
/// `folded`.
void render_operator_contents(const DrawnDocument &drawn, int slot,
                              const EnvelopeVoices &voices, bool folded) {
  auto &selection = drawn.operators.selection;
  auto &envelope_state = drawn.ui.envelope_states[slot];
  auto &instrument = drawn.document.patch().instrument;
  const auto &op = ym2612::operator_at(instrument, slot);

  const ImGuiStyle &style = ImGui::GetStyle();
  const float content_width = ImGui::GetContentRegionAvail().x;

  const bool sounds = drawn.ctx.services.patch_session.playback()
                          .operator_enable[static_cast<std::size_t>(slot)];
  if (!sounds) {
    ImGui::BeginDisabled();
  }
  if (folded) {
    render_envelope_image(
        op, envelope_state,
        ImVec2(content_width - frame_padding(), envelope_graph_height()),
        voices, ym2612::is_carrier(slot, instrument.algorithm), false);
    envelope_state.handles = {};
    envelope_state.handle_active = false;
    end_envelope_image();
    if (!sounds) {
      ImGui::EndDisabled();
    }
    return;
  }
  ImGui::PushItemWidth(hslider_width());

  const float row_left = ImGui::GetCursorPosX();
  operator_checkbox(drawn, slot, "Amplitude Modulation", "Amplitude Modulation",
                    &ym2612::OperatorSettings::amplitude_modulation_enable);
  if (slot == 0) {
    // Feedback is the channel's, so an edit of it spreads nowhere, but makes
    // OP1 the primary operator. It ends at the graph's right edge.
    constexpr float kFeedbackMaxWidth = 150.0f;
    ImGui::SameLine();
    const float row_end = row_left + content_width - frame_padding();
    const float width = std::max(std::min(row_end - ImGui::GetCursorPosX(),
                                          ui::scale::px(kFeedbackMaxWidth)),
                                 ImGui::GetFrameHeight());
    ImGui::SetCursorPosX(std::max(row_end - width, ImGui::GetCursorPosX()));
    ImGui::SetNextItemWidth(width);
    int feedback = instrument.feedback;
    const bool feedback_changed = named_slider_int("Feedback", &feedback, 0, 7);
    if (ImGui::IsItemActivated()) {
      note_operator_edit(selection, 0);
    }
    track_patch_history(drawn, "OP1 Feedback", "instrument.feedback");
    if (feedback_changed) {
      instrument.feedback = static_cast<uint8_t>(feedback);
    }
  }
  ImGui::Spacing();

  // The graph spans the panel, clear of the border at the right by as much as
  // the contents are at the left.
  const float block_left = ImGui::GetCursorPosX();
  // Carriers reach the output; modulators only feed other operators. Which
  // is which moves with the algorithm, so the graph says it on every one.
  const bool carrier = ym2612::is_carrier(slot, instrument.algorithm);
  const ImVec2 graph_size(content_width - frame_padding(),
                          envelope_graph_height());
  const ui::envelope::EnvelopeHandles handles =
      render_envelope_image(op, envelope_state, graph_size, voices, carrier,
                            selection.contains(slot));
  // Inside the graph's own window, which render_envelope_image leaves open:
  // an item anywhere else could not be hovered over the graph.
  render_envelope_handles(drawn, slot, handles);
  end_envelope_image();
  const float sliders_top = ImGui::GetCursorPosY();
  render_envelope_sliders(drawn, slot);

  // SSG-EG and the controls under it stand right of the sliders, as tall as
  // they are, where the narrowest fits, and under them otherwise. Either way
  // they reach the graph's right edge.
  const float side_right = block_left + content_width - frame_padding();
  const float side_left = block_left + hslider_width() + style.ItemSpacing.x;
  const bool beside_rates =
      side_right - side_left >= named_slider_fit_width("SSG EG Type", "0");
  if (beside_rates) {
    ImGui::SetCursorPos(ImVec2(side_left, sliders_top));
    ImGui::BeginGroup();
  } else {
    ImGui::Spacing();
  }
  ImGui::PushItemWidth(side_right - ImGui::GetCursorPosX());
  // The rows side_row_gap() apart, the SSG-EG ones and the rest the spacing
  // between items, as vslider_height() counts them.
  const float group_gap = style.ItemSpacing.y;
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, side_row_gap());

  // The diagram, as tall as a frame, takes what the checkbox leaves of the
  // row, down to twice its height; the checkbox is named while the name
  // fits as well, and the slider below names it anyway.
  const float ssg_height = ImGui::GetFrameHeight();
  const float row_room = block_left + content_width - frame_padding() -
                         ImGui::GetCursorPosX() - style.ItemSpacing.x -
                         ImGui::GetFrameHeight();
  const float ssg_name_width =
      style.ItemInnerSpacing.x + ImGui::CalcTextSize("SSG-EG").x;
  const float ssg_least_width = ssg_height * 2.0f;
  const bool ssg_named = row_room - ssg_name_width >= ssg_least_width;
  ssg_diagram(op.ssg_enable, op.ssg_type_envelope_control,
              ImVec2(std::max(ssg_named ? row_room - ssg_name_width : row_room,
                              ssg_least_width),
                     ssg_height));
  ImGui::SameLine();

  operator_checkbox(drawn, slot, ssg_named ? "SSG-EG" : "##SSG-EG", "SSG-EG",
                    &ym2612::OperatorSettings::ssg_enable);
  if (!ssg_named && ImGui::IsItemHovered()) {
    ImGui::SetTooltip("SSG-EG");
  }

  const bool ssg_enable = op.ssg_enable;
  if (!ssg_enable) {
    ImGui::BeginDisabled();
  }
  operator_slider(drawn, slot, ym2612::OperatorField::SsgType);
  if (!ssg_enable) {
    ImGui::EndDisabled();
  }

  ImGui::Dummy(ImVec2(0.0f, group_gap - side_row_gap() * 2.0f));

  operator_slider(drawn, slot, ym2612::OperatorField::KeyScale);

  static const char *multiple_labels[] = {
      "\u00d7\u00bd", "\u00d71",  "\u00d72",  "\u00d73", "\u00d74",  "\u00d75",
      "\u00d76",      "\u00d77",  "\u00d78",  "\u00d79", "\u00d710", "\u00d711",
      "\u00d712",     "\u00d713", "\u00d714", "\u00d715"};
  operator_slider(drawn, slot, ym2612::OperatorField::Multiple,
                  multiple_labels[op.multiple]);

  static const char *detune_labels[] = {"-3", "-2", "-1", "0", "1", "2", "3"};
  operator_slider(drawn, slot, ym2612::OperatorField::Detune,
                  detune_labels[ym2612::read_operator_field(
                      op, ym2612::OperatorField::Detune)]);

  ImGui::PopStyleVar();
  ImGui::PopItemWidth();
  if (beside_rates) {
    ImGui::EndGroup();
  }
  ImGui::PopItemWidth();

  if (!sounds) {
    ImGui::EndDisabled();
  }
}

} // namespace

void render_operator_editor(const DrawnDocument &drawn, int slot,
                            const EnvelopeVoices &voices, bool stacked) {
  auto &selection = drawn.operators.selection;

  ImGui::PushID(slot);

  // A muted operator is drawn faint and answers only its context menu, which
  // turns it back on.
  const bool sounds = drawn.ctx.services.patch_session.playback()
                          .operator_enable[static_cast<std::size_t>(slot)];

  const ImVec2 block_min = ImGui::GetCursorScreenPos();
  // Not GetColumnWidth(): a column clips its draw list tighter than that,
  // and the right border falls outside.
  const float frame_width = std::max(ImGui::GetContentRegionAvail().x, 1.0f);

  // The header straddles the top border, set in from its left end as the
  // sections' titles above are.
  const float header_height = ImGui::GetFrameHeight();
  const ImVec2 frame_min(block_min.x, block_min.y + header_height * 0.5f);
  // The fill goes under the contents once their height is known.
  ImDrawListSplitter layers;
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  layers.Split(draw_list, 2);
  layers.SetCurrentChannel(draw_list, 1);
  const float header_x = block_min.x + ImGui::GetStyle().SeparatorTextPadding.x;
  ImGui::BeginDisabled(!sounds);
  const OperatorHeader header = render_operator_header(
      drawn.document.id(), slot, ImVec2(header_x, block_min.y));
  ImGui::EndDisabled();
  const float gap_from_x = header_x - header_gap();
  const float gap_to_x =
      std::min(header.end_x + header_gap(), frame_min.x + frame_width);

  ImGui::SetCursorScreenPos(
      ImVec2(frame_min.x + frame_padding(),
             block_min.y + header_height + frame_padding()));
  ImGui::BeginGroup();
  // Stacked, an operator not being edited shows its graph alone.
  render_operator_contents(drawn, slot, voices,
                           stacked && !selection.contains(slot));
  ImGui::EndGroup();

  const float content_height =
      ImGui::GetItemRectMax().y - frame_min.y + frame_padding();
  // Side by side, all four drawn to the tallest one's height so the borders
  // line up. From the previous frame; measuring and applying in one would
  // need two passes. Stacked, each is as tall as it needs.
  drawn.ui.next_operator_height =
      std::max(drawn.ui.next_operator_height, content_height);
  const float frame_height =
      stacked ? content_height
              : std::max(content_height, drawn.ui.operator_height);
  const ImVec2 frame_max(frame_min.x + frame_width, frame_min.y + frame_height);
  // Claim the full block so the columns row and the scroll extent account
  // for the header, the padding and any borrowed height.
  ImGui::SetCursorScreenPos(ImVec2(block_min.x, frame_max.y));

  // By rectangle rather than an invisible button underneath, which would
  // have to yield hover to every widget on top of it -- IsAnyItemHovered
  // reports that directly.
  const bool window_hovered =
      ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
  // From block_min: the header sits above the border, and clicking beside
  // the label should select too.
  const bool frame_hovered =
      window_hovered && ImGui::IsMouseHoveringRect(block_min, frame_max);
  const bool on_background =
      sounds && frame_hovered && !ImGui::IsAnyItemHovered();
  // Not while something is being dragged, so a slider drag that wanders out
  // does not light up the operator it passes over.
  const bool background_hovered = on_background && !ImGui::IsAnyItemActive();
  layers.SetCurrentChannel(draw_list, 0);
  if (sounds) {
    using styles::MegatoyCol;
    draw_list->AddRectFilled(
        frame_min, frame_max,
        styles::color_u32(selection.contains(slot)
                              ? MegatoyCol::OperatorBgSelected
                          : background_hovered ? MegatoyCol::OperatorBgHovered
                                               : MegatoyCol::OperatorBg),
        ImGui::GetStyle().TabRounding);
  }
  layers.Merge(draw_list);

  if (header.name_clicked ||
      (on_background && ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
    note_operator_click(selection, slot);
    drawn.ui.operator_click_claimed = true;
    drawn.ui.reveal_press_slot = slot;
  }
  if (drawn.ui.reveal_press_slot == slot &&
      ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
    drawn.ui.reveal_press_slot = -1;
    if (!was_dragged()) {
      scroll_reveal::request(block_min.y, frame_max.y);
    }
  }
  drag_from_background(drawn.ui, drawn.document.id(), slot,
                       on_background &&
                           ImGui::IsMouseClicked(ImGuiMouseButton_Left));

  const bool receiving =
      sounds && operator_drop_target(drawn, slot, block_min, frame_max);

  // Anywhere in the frame, including on a slider, which ignores right-click.
  if (frame_hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
    if (!selection.contains(slot)) {
      selection.select_only(slot);
    }
    drawn.ui.operator_click_claimed = true;
    ImGui::OpenPopup("##operator_menu");
  }
  if (ui::begin_popup("##operator_menu")) {
    ImGuiMenuBuilder menu;
    operator_command_items(menu, drawn.ctx, drawn.document);
    // Whether the operator is heard, as the operators' menu sets it.
    ImGui::Separator();
    if (ImGui::MenuItem(("Mute " + app::operator_slot_label(slot)).c_str(),
                        nullptr, !sounds)) {
      drawn.ctx.services.patch_session.playback()
          .operator_enable[static_cast<std::size_t>(slot)] = !sounds;
    }
    ui::end_popup();
  }

  draw_operator_frame(
      frame_min, frame_max, gap_from_x, gap_to_x,
      receiving ? ImGui::GetColorU32(ImGuiCol_DragDropTarget)
                : operator_frame_color(sounds && selection.contains(slot),
                                       sounds && selection.primary == slot,
                                       background_hovered));

  ImGui::PopID();
}

void echo_selection_highlights(const DrawnDocument &drawn) {
  const auto &selection = drawn.operators.selection;
  auto &states = drawn.ui.envelope_states;
  for (int slot = 0; slot < 4; ++slot) {
    auto &echoed = states[slot].echoed;
    echoed = std::exchange(states[slot].quick_edit, {});
    for (int other = 0; other < 4; ++other) {
      if (other != slot && selection.contains(slot) &&
          selection.contains(other)) {
        raise(echoed, states[other].own);
        raise(echoed, states[other].handles);
      }
    }
  }
}

} // namespace ui
