#include "gui/layouts.hpp"

#include "gui/areas.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <string>
#include <utility>

namespace ui::layouts {

namespace {

constexpr float kEditorMinWidth = 300.0f;
constexpr float kBrowserMinWidth = 210.0f;
// The library let go narrower than this by its divider closes.
constexpr float kBrowserCloseWidth = 120.0f;

/// Set as the library's divider is let go narrow enough to close it, until
/// take_library_dragged_shut.
bool library_dragged_shut = false;

/// The most of the window's height the footer takes when it grows.
constexpr float kFooterMaxShare = 0.6f;
/// The left column's share of the window's width, as the default lays out.
constexpr float kLeftColumnShare = 0.26f;
constexpr float kWaveformShareAbove = 0.40f;

/// The waveform's share of the footer above the keyboard, kept from the last
/// time it was there so dragging it sticks.
float waveform_share_above = kWaveformShareAbove;

/// The widths of the left column, the library's and the waveform's, and of the
/// rest, given last by a drag of either's divider or a layout; 0 until they are
/// read from the layout.
struct ColumnWidths {
  float left = 0.0f;
  float right = 0.0f;
} columns;

/// The group `node` is the part `side` of; null when there is none.
ImGuiDockNode *split_of(const ImGuiDockNode *node, int side) {
  ImGuiDockNode *split = node != nullptr ? node->ParentNode : nullptr;
  return split != nullptr && split->IsSplitNode() &&
                 split->ChildNodes[side] == node
             ? split
             : nullptr;
}

/// The row across the window whose left part is the group the view `name` is
/// docked in, whether or not it shows; null when there is none.
ImGuiDockNode *row_of(const char *name) {
  const ImGuiID id = ImHashStr(name);
  const ImGuiWindow *window = ImGui::FindWindowByID(id);
  const ImGuiWindowSettings *saved = ImGui::FindWindowSettingsByID(id);
  const ImGuiID dock_id = window != nullptr  ? window->DockId
                          : saved != nullptr ? saved->DockId
                                             : 0;
  ImGuiDockNode *row =
      split_of(ImGui::DockContextFindNodeByID(GImGui, dock_id), 0);
  if (row == nullptr || row->SplitAxis != ImGuiAxis_X) {
    return nullptr;
  }
  for (const ImGuiDockNode *above = row->ParentNode; above != nullptr;
       above = above->ParentNode) {
    if (above->SplitAxis == ImGuiAxis_X) {
      return nullptr;
    }
  }
  return row;
}

/// The rows the left column is in, the library's and the waveform's.
std::array<ImGuiDockNode *, 2> column_rows() {
  return {row_of(ui::LIBRARY_ID), row_of(ui::WAVEFORM_TITLE)};
}

/// ImGui's ID of the divider between `split`'s two parts; 0 before the dock
/// space is laid out.
ImGuiID divider_id(const ImGuiDockNode &split) {
  const ImGuiDockNode *root =
      ImGui::DockNodeGetRootNode(const_cast<ImGuiDockNode *>(&split));
  if (root->HostWindow == nullptr) {
    return 0;
  }
  // ImGui names it under the split's ID in the dock space's window.
  const int split_id = static_cast<int>(split.ID);
  return ImHashStr(
      "##Splitter", 0,
      ImHashData(&split_id, sizeof(split_id), root->HostWindow->ID));
}

void collect_top_nodes(ImGuiDockNode *node, float top,
                       std::vector<ImGuiDockNode *> &nodes) {
  if (node == nullptr || !node->IsVisible) {
    return;
  }
  if (node->IsSplitNode()) {
    collect_top_nodes(node->ChildNodes[0], top, nodes);
    collect_top_nodes(node->ChildNodes[1], top, nodes);
    return;
  }
  if (node->Pos.y <= top + 0.5f) {
    nodes.push_back(node);
  }
}

} // namespace

std::vector<ImGuiDockNode *> top_nodes() {
  std::vector<ImGuiDockNode *> nodes;
  ImGuiDockNode *root =
      ImGui::DockBuilderGetNode(ImGui::GetMainViewport()->ID);
  if (root != nullptr) {
    collect_top_nodes(root, root->Pos.y, nodes);
  }
  std::sort(nodes.begin(), nodes.end(),
            [](const ImGuiDockNode *a, const ImGuiDockNode *b) {
              return a->Pos.x < b->Pos.x;
            });
  return nodes;
}

ImGuiDockNode *top_left_node() {
  const auto nodes = top_nodes();
  return nodes.empty() ? nullptr : nodes.front();
}

ImGuiDockNode *top_left_editor_node() {
  for (ImGuiDockNode *node : top_nodes()) {
    if (!areas::holds_side_view(*node)) {
      return node;
    }
  }
  return ImGui::DockBuilderGetCentralNode(ImGui::GetMainViewport()->ID);
}

ImGuiDockNode *top_right_node() {
  const auto nodes = top_nodes();
  return nodes.empty() ? nullptr : nodes.back();
}

ImU32 divider_color(const ImGuiDockNode &split) {
  // ImGui's own delay, for the pointer to cross a divider without lighting it.
  constexpr float kDelay = 0.04f;
  const ImGuiContext &g = *GImGui;
  const auto rows = column_rows();
  const bool column = &split == rows[0] || &split == rows[1];
  const auto is_divider = [&](ImGuiID id) {
    return id != 0 &&
           (id == divider_id(split) ||
            (column && std::ranges::any_of(rows, [id](const auto *row) {
               return row != nullptr && id == divider_id(*row);
             })));
  };
  if (is_divider(g.ActiveId)) {
    return ImGui::GetColorU32(ImGuiCol_SeparatorActive);
  }
  if (is_divider(g.HoveredId) && g.HoveredIdTimer >= kDelay) {
    return ImGui::GetColorU32(ImGuiCol_SeparatorHovered);
  }
  return 0;
}

void draw_column_divider() {
  ImRect line(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
  const ImGuiDockNode *shown = nullptr;
  for (const ImGuiDockNode *row : column_rows()) {
    if (row == nullptr || !row->ChildNodes[0]->IsVisible ||
        !row->ChildNodes[1]->IsVisible) {
      continue;
    }
    shown = row;
    line.Add(ImVec2(row->ChildNodes[0]->Rect().Max.x, row->Pos.y));
    line.Add(ImVec2(row->ChildNodes[1]->Pos.x, row->Rect().Max.y));
  }
  const ImU32 color = shown != nullptr ? divider_color(*shown) : 0;
  if (color == 0) {
    return;
  }
  ImDrawList *draw_list =
      ImGui::DockNodeGetRootNode(const_cast<ImGuiDockNode *>(shown))
          ->HostWindow->DrawList;
  draw_list->AddRectFilled(line.Min, line.Max,
                           ImGui::GetColorU32(ImGuiCol_WindowBg));
  draw_list->AddRectFilled(line.Min, line.Max, color);
}

bool window_is_narrow() {
  return ImGui::GetMainViewport()->WorkSize.x <
         ui::scale::px(kEditorMinWidth + kBrowserMinWidth);
}

void build_default_layout(unsigned int dockspace_id) {
  ImGuiID dock_main_id = dockspace_id;

  ImGuiID doc_id_down = ImGui::DockBuilderSplitNode(
      dock_main_id, ImGuiDir_Down, 0.23f, nullptr, &dock_main_id);

  ImGuiID doc_id_down_left = ImGui::DockBuilderSplitNode(
      doc_id_down, ImGuiDir_Left, kLeftColumnShare, nullptr, &doc_id_down);
  waveform_share_above = kWaveformShareAbove;

  ImGuiID dock_id_left = ImGui::DockBuilderSplitNode(
      dock_main_id, ImGuiDir_Left, kLeftColumnShare, nullptr, &dock_main_id);
  columns = {};

  ImGui::DockBuilderDockWindow(
      patch_editor_window_title(PATCH_EDITOR_TITLE, 1).c_str(), dock_main_id);
  // The other documents' editor windows join the first as tabs, those only
  // remembered from before too, so none comes back where it used to be.
  const auto is_other_editor = [](std::string_view name) {
    return areas::is_editor_window(name) &&
           window_id(name) != PATCH_EDITOR_TITLE;
  };
  for (const ImGuiWindow *window : GImGui->Windows) {
    if (is_other_editor(window->Name)) {
      ImGui::DockBuilderDockWindow(window->Name, dock_main_id);
    }
  }
  for (ImGuiWindowSettings *settings = GImGui->SettingsWindows.begin();
       settings != nullptr;
       settings = GImGui->SettingsWindows.next_chunk(settings)) {
    if (is_other_editor(settings->GetName())) {
      settings->DockId = dock_main_id;
    }
  }
  ImGui::DockBuilderDockWindow(ui::LIBRARY_ID, dock_id_left);

  ImGui::DockBuilderDockWindow(ui::SOFT_KEYBOARD_TITLE, doc_id_down);
  ImGui::DockBuilderDockWindow(ui::PATCH_LAB_TITLE, doc_id_down);

  ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, doc_id_down_left);
}

void fit_footer_to_width() {
  const ImGuiWindow *waveform = ImGui::FindWindowByName(ui::WAVEFORM_TITLE);
  if (waveform == nullptr || !waveform->WasActive) {
    return;
  }
  ImGuiDockNode *footer = split_of(waveform->DockNode, 0);
  if (footer == nullptr) {
    return;
  }
  const ImGuiAxis was = footer->SplitAxis;
  const ImGuiAxis axis = window_is_narrow() ? ImGuiAxis_Y : ImGuiAxis_X;
  if (axis == was) {
    return;
  }

  ImGuiDockNode *above = waveform->DockNode;
  ImGuiDockNode *other = footer->ChildNodes[1];
  const float both = above->Size.y + other->Size.y;
  if (was == ImGuiAxis_Y && both > 0.0f) {
    waveform_share_above = above->Size.y / both;
  }
  // The keyboard's area keeps its height: the footer grows by the
  // waveform's when stacking it on top, and gives that back after. The frame
  // still has its height from before the window changed.
  const ImGuiDockNode *frame = split_of(footer, 1);
  ImVec2 size = footer->Size;
  if (frame != nullptr && frame->SplitAxis == ImGuiAxis_Y) {
    size.y = axis == ImGuiAxis_Y ? size.y / (1.0f - waveform_share_above) +
                                       GImGui->Style.DockingSeparatorSize
                                 : other->Size.y;
    size.y =
        ImMin(size.y, ImGui::GetMainViewport()->WorkSize.y * kFooterMaxShare);
    footer->SizeRef.y = size.y;
    frame->ChildNodes[0]->SizeRef.y = ImMax(frame->Size.y - size.y, 1.0f);
  }

  footer->SplitAxis = axis;
  above->SizeRef = other->SizeRef = size;
  // Side by side, fit_columns_to_width gives them their widths.
  if (axis == ImGuiAxis_Y) {
    above->SizeRef.y = size.y * waveform_share_above;
    other->SizeRef.y = size.y - above->SizeRef.y;
  }
  ImGui::MarkIniSettingsDirty();
}

void fit_footer_to_waveform(bool now) {
  // Whether the waveform was wanted last frame; its height when last laid
  // out, and the footer and frame height it was measured in.
  static std::optional<bool> shown;
  static float waveform_height = 0.0f;
  static ImGuiID measured_footer = 0;
  static float measured_frame_height = 0.0f;

  // Closed, the window leaves its group but keeps its id, which keeps the
  // group in the tree.
  const ImGuiWindow *waveform = ImGui::FindWindowByName(ui::WAVEFORM_TITLE);
  const ImGuiDockNode *node =
      waveform != nullptr && waveform->DockId != 0
          ? ImGui::DockContextFindNodeByID(GImGui, waveform->DockId)
          : nullptr;
  ImGuiDockNode *footer = split_of(node, 0);
  if (footer == nullptr) {
    return;
  }
  const ImGuiDockNode *frame = split_of(footer, 1);
  const bool stacked = footer->SplitAxis == ImGuiAxis_Y && frame != nullptr &&
                       frame->SplitAxis == ImGuiAxis_Y;

  // `now` is the preference, so the footer changes in the frame the
  // waveform first goes or comes, before the dockspace moves anything.
  const bool changed = shown.has_value() && *shown != now;
  shown = now;
  const float separator = GImGui->Style.DockingSeparatorSize;
  if (!changed) {
    if (now && node->IsVisible && stacked) {
      waveform_height = node->Size.y + separator;
      measured_footer = footer->ID;
      measured_frame_height = frame->Size.y;
    }
    return;
  }
  if (!stacked) {
    return;
  }
  // Stacked on the keyboard, the waveform's height comes from the editor
  // and goes back to it: the keyboard keeps its own.
  float height = footer->Size.y;
  if (now) {
    // A height measured in another layout, or at another window height,
    // does not fit this one; the default share does.
    const bool measured_here =
        waveform_height > 0.0f && measured_footer == footer->ID &&
        ImAbs(measured_frame_height - frame->Size.y) < 1.0f;
    height = measured_here ? height + waveform_height
                           : height / (1.0f - waveform_share_above);
    height = ImMin(height, frame->Size.y * kFooterMaxShare);
  } else {
    height = ImMax(height - (node->Size.y + separator),
                   GImGui->Style.WindowMinSize.y);
  }
  footer->SizeRef.y = height;
  frame->ChildNodes[0]->SizeRef.y = frame->Size.y - height;
  ImGui::MarkIniSettingsDirty();
}

void fit_columns_to_width() {
  if (window_is_narrow()) {
    return;
  }
  const auto [library, waveform] = column_rows();
  const ImGuiDockNode *read_from = library != nullptr ? library : waveform;
  if (read_from == nullptr) {
    return;
  }
  const ImGuiContext &g = *GImGui;
  const float total = ImGui::GetMainViewport()->WorkSize.x;
  const float least = ui::scale::px(kBrowserMinWidth);
  const auto give = [&](ImGuiDockNode *row, float left) {
    if (row != nullptr) {
      row->ChildNodes[0]->SizeRef.x = left;
      row->ChildNodes[1]->SizeRef.x =
          ImMax(total - g.Style.DockingSeparatorSize - left, 1.0f);
    }
  };
  const auto take = [&](float left) {
    columns.left = ImClamp(
        left, least, ImMax(least, total - ui::scale::px(kEditorMinWidth)));
    columns.right = total - columns.left;
  };
  if (columns.left <= 0.0f) {
    take(read_from->ChildNodes[0]->SizeRef.x);
  }

  for (ImGuiDockNode *row : {library, waveform}) {
    if (row == nullptr || g.ActiveId == 0 || g.ActiveId != divider_id(*row)) {
      continue;
    }
    // ImGui moves the divider held; the other row's is put at the same place
    // for the same frame. Only once let go do the least widths hold, and does
    // the library's divider close the library.
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      const float least_held = g.Style.WindowMinSize.x;
      give(row == library ? waveform : library,
           ImClamp(g.IO.MousePos.x - g.ActiveIdClickOffset.x +
                       g.WindowsBorderHoverPadding - row->Pos.x,
                   least_held, ImMax(least_held, total - least_held)));
      return;
    }
    const float left = row->ChildNodes[0]->Size.x;
    if (row == library && left < ui::scale::px(kBrowserCloseWidth)) {
      library_dragged_shut = true;
    } else {
      take(left);
    }
  }
  const float left =
      std::round(ImMax(least, ImMin(columns.left, total - columns.right)));
  give(library, left);
  give(waveform, left);
}

float library_min_width() { return ui::scale::px(kBrowserMinWidth); }

bool take_library_dragged_shut() {
  return std::exchange(library_dragged_shut, false);
}

} // namespace ui::layouts
