#include "patch_editor.hpp"

#include "app/document_actions.hpp"
#include "app/operator_commands.hpp"
#include "app/services.hpp"
#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/components/named_slider.hpp"
#include "gui/components/operator_commands.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/scroll_reveal.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/tab_bar_lines.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "operator_editor.hpp"
#include "patch_editor_header.hpp"
#include "patch_editor_tabs.hpp"
#include "patch_editor_tools.hpp"
#include "view_patch_drop.hpp"

#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ui {

void track_patch_history(const DrawnDocument &drawn, const std::string &label,
                         const std::string &merge_key) {
  if (ImGui::IsItemActivated()) {
    app::begin_change(drawn.ctx, drawn.document.id(), label, merge_key);
  }
  if (ImGui::IsItemDeactivatedAfterEdit()) {
    app::commit_change(drawn.ctx);
  }
}

void register_slider(const DrawnDocument &drawn, const char *slider,
                     uint8_t &value, int maximum, const char *label,
                     const char *merge_key, const char *value_format) {
  int shown = std::min<int>(value, maximum);
  const bool changed =
      named_slider_int(slider, &shown, 0, maximum, value_format);
  // Before the write, as the step begins with what the patch was.
  track_patch_history(drawn, label, merge_key);
  if (changed) {
    value = static_cast<uint8_t>(shown);
  }
}

namespace {

void render_operator_section(const DrawnDocument &drawn,
                             const EnvelopeVoices &voices) {
  auto &ui = drawn.ui;
  const auto avail_width = ImGui::GetContentRegionAvail().x;
  const float column_min_width = ui::scale::px(250.0f);
  const int columns = avail_width > column_min_width * 4   ? 4
                      : avail_width > column_min_width * 2 ? 2
                                                           : 1;
  ImGui::Columns(columns, "operation_columns", false);

  // The four frames share one height so their borders line up; each operator
  // reports what it needed and the tallest wins the next frame.
  ui.next_operator_height = 0.0f;
  ui.operator_click_claimed = false;
  echo_selection_highlights(drawn);
  for (int slot = 0; slot < 4; slot++) {
    render_operator_editor(drawn, slot, voices, columns == 1);

    ImGui::Spacing();
    ImGui::NextColumn();
  }
  ui.operator_height = ui.next_operator_height;
  ImGui::Columns(1);
}

/// Copy, paste and swap while the patch editor has the keyboard: Ctrl+C in
/// the browser or a text field is theirs.
void handle_operator_shortcuts(const DrawnDocument &drawn) {
  const ImGuiIO &io = ImGui::GetIO();
  if (io.WantTextInput ||
      !ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)) {
    return;
  }
  if (!io.KeyCtrl && !io.KeySuper) {
    return;
  }

  if (io.KeyShift) {
    if (ImGui::IsKeyPressed(ImGuiKey_X, false)) {
      app::swap_operators(drawn.ctx, drawn.document);
    }
    return;
  }
  if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
    copy_operators(drawn.ctx, drawn.document);
  } else if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
    paste_operators(drawn.ctx, drawn.document);
  }
}

/**
 * Escape, or a click that landed on nothing, drops the selection.
 *
 * Called after the operators are drawn so IsAnyItemHovered() already
 * accounts for them: a click inside an operator is a click on something.
 */
void handle_operator_deselect(app::OperatorSelection &selection,
                              bool click_claimed) {
  if (selection.empty()) {
    return;
  }

  const ImGuiIO &io = ImGui::GetIO();
  if (!io.WantTextInput &&
      ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
      ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
    selection.clear();
    return;
  }

  // An operator's own background is not "nothing": the click that selected
  // it looks exactly like a click on the window behind it, so the operators
  // say when one was theirs.
  if (!click_claimed &&
      ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
      ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
      !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
    selection.clear();
  }
}

bool is_patch_editor_window(const ImGuiWindow *window) {
  return window != nullptr &&
         std::string_view(window->Name)
                 .find(std::string("###") + PATCH_EDITOR_TITLE) !=
             std::string_view::npos;
}

/// Give every document a window slot, the lowest number no other open
/// document holds.
void assign_window_slots(UiContext &ctx) {
  const auto &documents = ctx.services.patch_session.documents();
  std::vector<int> taken;
  for (const auto &document : documents) {
    const int slot = ctx.view.document_ui(document->id()).window_slot;
    if (slot > 0) {
      taken.push_back(slot);
    }
  }
  for (const auto &document : documents) {
    auto &ui = ctx.view.document_ui(document->id());
    if (ui.window_slot > 0) {
      continue;
    }
    int slot = 1;
    while (std::find(taken.begin(), taken.end(), slot) != taken.end()) {
      ++slot;
    }
    ui.window_slot = slot;
    taken.push_back(slot);
  }
}

/**
 * Across the top of a document whose file was written outside megatoy while
 * it had unsaved changes: take the file's contents, or keep the edits and
 * count the file's contents as what they differ from.
 */
void render_disk_change_bar(AppContext &ctx, patches::DocumentId id,
                            const ym2612::Patch &disk_version) {
  ImGui::AlignTextToFramePadding();
  ImGui::TextColored(styles::color(styles::MegatoyCol::TextHighlight),
                     ICON_MEGATOY_TRIANGLE_EXCLAMATION
                     " The file was changed outside megatoy.");
  ImGui::SameLine();
  const bool reload = ImGui::Button("Reload");
  ImGui::SameLine();
  // Either answer ends `disk_version`.
  if (ImGui::Button("Keep Mine")) {
    ctx.services.patch_session.accept_disk_version(id, disk_version,
                                                   /*replace=*/false);
  } else if (reload) {
    app::reload_from_disk(ctx, id, disk_version);
  }
  ImGui::Separator();
}

struct EditorFrame {
  EnvelopeVoices voices;
  /// Some editor window had the keyboard as the frame began.
  bool editor_focused = false;
  /// The dock node of the window that had it.
  const ImGuiDockNode *focused_node = nullptr;
  /// The dock node of the first editor window drawn this frame.
  ImGuiID first_dock_id = 0;
  std::vector<patches::DocumentId> to_close;
};

void render_document_window(UiContext &ctx, patches::PatchDocument &document,
                            EditorFrame &frame) {
  const auto id = document.id();
  auto &ui = ctx.view.document_ui(id);
  // Asked for while the window is not shown too, so that loading another patch
  // and coming back to this one drops the selection.
  auto &operators = app::operator_edit(ctx, document);
  auto &session = ctx.services.patch_session;

  const auto title = document_window_title(ctx, document);
  const ImGuiWindow *existing = ImGui::FindWindowByName(title.c_str());
  ImGuiDockNode *node = existing != nullptr ? existing->DockNode : nullptr;
  areas::keep_in_area(areas::Area::Main, title.c_str(), 0,
                      ctx.view.editor_dock_id);

  // A document dropped on a view goes into that view's dock node, and takes
  // the keys there.
  const ImGuiID dropped_on = std::exchange(ui.dock_target, 0u);
  ImGuiDockNode *drop_node =
      dropped_on != 0 ? ImGui::DockContextFindNodeByID(GImGui, dropped_on)
                      : nullptr;
  bool docking = false;
  if (drop_node != nullptr && ui.window_placed) {
    ImGui::SetNextWindowDockID(dropped_on, ImGuiCond_Always);
    node = drop_node;
    docking = true;
  }
  // A document's window opens beside the one the user was working in. The
  // slot may have been another document's before, so its scroll goes too.
  if (!ui.window_placed) {
    ui.window_placed = true;
    for (const ImGuiID dock_id :
         {drop_node != nullptr ? dropped_on : 0u,
          static_cast<ImGuiID>(ctx.view.editor_dock_id), frame.first_dock_id}) {
      if (dock_id == 0) {
        continue;
      }
      if (ImGuiDockNode *target =
              ImGui::DockContextFindNodeByID(GImGui, dock_id)) {
        ImGui::SetNextWindowDockID(dock_id, ImGuiCond_Always);
        node = target;
        docking = true;
        break;
      }
    }
    ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));
  }
  // A position given to a window that has none yet undocks it.
  if (!docking) {
    ImGui::SetNextWindowPos(ui::scale::px(ImVec2(400, 50)),
                            ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ui::scale::px(ImVec2(400, 600)),
                             ImGuiCond_FirstUseEver);
  }

  // Brought forward with the keyboard only when another editor window, or a
  // window sharing its dock node, has it -- a focused tab keeps its node
  // showing it. Otherwise whatever the user was typing into keeps the keys.
  const bool reveal = ctx.state.reveal_document == id;
  const bool take_focus =
      reveal && (drop_node != nullptr || frame.editor_focused ||
                 (node != nullptr && frame.focused_node == node));
  if (take_focus) {
    ImGui::SetNextWindowFocus();
  }

  const bool preview = !document.pinned();
  bool open = true;
  if (preview) {
    push_preview_label_style();
  }
  const bool was_active = id == session.active_document_id();
  ImGui::PushStyleColor(ImGuiCol_WindowBg,
                        styles::color(styles::MegatoyCol::PatchEditorBg));
  // Marked unsaved, a document's tab stays in place when its close button
  // is pressed, while the user is asked about the changes.
  const bool visible = ui::begin_window(
      title.c_str(), session.can_close_document(id) ? &open : nullptr,
      ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoCollapse |
          (document.is_modified() ? ImGuiWindowFlags_UnsavedDocument : 0));
  ImGui::PopStyleColor();
  // A tab bar is dimmed while its node does not have the keys, which the
  // active document's often lacks: a click in the browser keeps them there.
  // Its bar stays lit regardless, so it can be told from the others.
  if (was_active) {
    keep_tab_bar_lit();
  }
  if (preview) {
    pop_preview_label_style();
  }
  // Right after Begin() the last item is the window's tab, or its title bar
  // when it is not docked: a double click there keeps the preview open.
  if (preview && ImGui::IsItemHovered() &&
      ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
    session.pin(id);
  }
  if (reveal &&
      (take_focus || bring_window_forward(ImGui::GetCurrentWindow()))) {
    ctx.state.reveal_document.reset();
  }
  if (frame.first_dock_id == 0) {
    frame.first_dock_id = ImGui::GetWindowDockID();
  }

  // The window the user turns to is the active document: focusing it, or
  // clicking into it before the focus has moved.
  const bool focused =
      ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
  const bool clicked = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                       (ImGui::IsMouseClicked(ImGuiMouseButton_Left) ||
                        ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
                        ImGui::IsMouseClicked(ImGuiMouseButton_Middle));
  if ((focused && !ui.window_focused) || clicked) {
    app::activate_document(ctx, id);
  }
  ui.window_focused = focused;

  const bool is_active = id == session.active_document_id();
  if (is_active) {
    ctx.view.editor_dock_id = ImGui::GetWindowDockID();
  }

  if (visible) {
    const DrawnDocument drawn{ctx, document, ui, operators};
    // Keyed by document, so a window slot that showed another document
    // keeps nothing of it.
    ImGui::PushID(static_cast<int>(id));
    if (const auto &version = document.disk_version()) {
      render_disk_change_bar(ctx, id, *version);
    }
    render_document_header(drawn, is_active);
    ImGui::Spacing();
    for (auto &envelope : ui.envelope_states) {
      envelope.new_patch = ui.drawn_source != document.source();
    }
    ui.drawn_source = document.source();
    // Only the active document is what the chip is playing.
    render_operator_section(drawn, is_active ? frame.voices : EnvelopeVoices{});
    render_patch_editor_tools(drawn);
    handle_operator_deselect(operators.selection, ui.operator_click_claimed);
    handle_operator_shortcuts(drawn);
    scroll_reveal::step();
    ImGui::PopID();
  }
  view_patch_drop_target();
  ImGui::End();

  if (!open) {
    frame.to_close.push_back(id);
  }
}

} // namespace

bool patch_editor_has_focus() {
  const ImGuiWindow *focused = GImGui->NavWindow;
  return focused != nullptr && is_patch_editor_window(focused->RootWindow);
}

void render_patch_editors(UiContext &ctx) {
  auto &session = ctx.services.patch_session;
  assign_window_slots(ctx);

  EditorFrame frame;
  // Read once, so all four graphs draw the same instant -- and so the audio
  // thread's publication is sampled once a frame rather than four times.
  frame.voices =
      collect_envelope_voices(ctx.services.audio_manager.voice_activity());
  frame.editor_focused = patch_editor_has_focus();
  if (const ImGuiWindow *focused = GImGui->NavWindow) {
    frame.focused_node = focused->RootWindow->DockNode;
  }

  std::vector<patches::DocumentId> ids;
  for (const auto &document : session.documents()) {
    ids.push_back(document->id());
  }
  for (const auto id : ids) {
    if (auto *document = session.find_document(id)) {
      render_document_window(ctx, *document, frame);
    }
  }
  for (const auto id : frame.to_close) {
    app::request_close_document(ctx, id);
  }
}

} // namespace ui
