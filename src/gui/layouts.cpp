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
// The library and the waveform let go narrower than this by a divider close.
constexpr float kColumnCloseWidth = 120.0f;

/// Set as either's divider is let go narrow enough to close them, until
/// take_column_dragged_shut.
bool column_dragged_shut = false;

/// The most of the window's height the footer takes when it grows.
constexpr float kFooterMaxShare = 0.6f;
/// The keyboard's area's height where the layout has none for the footer.
constexpr float kFooterHeight = 180.0f;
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

/// The group the view `name` is docked in, whether or not it shows; null when
/// there is none.
ImGuiDockNode *group_of(const char *name) {
  const ImGuiID id = ImHashStr(name);
  ImGuiID dock_id = 0;
  if (const ImGuiWindow *window = ImGui::FindWindowByID(id)) {
    dock_id = window->DockId;
  } else if (const auto *saved = ImGui::FindWindowSettingsByID(id)) {
    dock_id = saved->DockId;
  }
  return ImGui::DockContextFindNodeByID(GImGui, dock_id);
}

/// The row across the window whose left part is the group the view `name` is
/// docked in; null when there is none.
ImGuiDockNode *row_of(const char *name) {
  ImGuiDockNode *row = split_of(group_of(name), 0);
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

/// Whether `footer` lies below the rest, with a height of its own.
bool is_below_the_rest(const ImGuiDockNode &footer) {
  const ImGuiDockNode *frame = split_of(&footer, 1);
  return frame != nullptr && frame->SplitAxis == ImGuiAxis_Y;
}

// The footer's heights are worked out from SizeRef, the one the layout keeps
// while the window is too low for it; Size is what the window has room for.

/// Reads the waveform's share from `footer`, where it is above the keyboard.
void read_waveform_share(const ImGuiDockNode &footer) {
  const float above = footer.ChildNodes[0]->SizeRef.y;
  const float both = above + footer.ChildNodes[1]->SizeRef.y;
  if (both > 0.0f) {
    waveform_share_above = above / both;
  }
}

/// The footer's height with the waveform on the keyboard's area, which is
/// `keyboard` high and stays so while the footer is within its most.
float height_with_waveform(float keyboard) {
  const float both = std::round(keyboard / (1.0f - waveform_share_above)) +
                     GImGui->Style.DockingSeparatorSize;
  // A window lower than the keyboard's area alone does not lower them for good.
  const float room = ImGui::GetMainViewport()->WorkSize.y;
  return room > keyboard ? ImMax(keyboard, ImMin(both, room * kFooterMaxShare))
                         : both;
}

/// The height of the keyboard's area in `footer` with the waveform on it.
float height_without_waveform(const ImGuiDockNode &footer) {
  const float both = footer.SizeRef.y - GImGui->Style.DockingSeparatorSize;
  return ImMax(std::round(both * (1.0f - waveform_share_above)),
               GImGui->Style.WindowMinSize.y);
}

void set_footer_height(ImGuiDockNode &footer, float height) {
  const ImGuiDockNode &frame = *footer.ParentNode;
  footer.SizeRef.y = height;
  frame.ChildNodes[0]->SizeRef.y = ImMax(frame.Size.y - height, 1.0f);
  ImGui::MarkIniSettingsDirty();
}

/// Shares `footer`'s height out between the waveform and the keyboard under it.
void share_footer_height(ImGuiDockNode &footer) {
  const float height = footer.SizeRef.y;
  footer.ChildNodes[0]->SizeRef.y = height * waveform_share_above;
  footer.ChildNodes[1]->SizeRef.y = height * (1.0f - waveform_share_above);
}

/// ImGui's ID of the divider between `split`'s two parts; 0 before the dock
/// space is laid out.
ImGuiID divider_id(const ImGuiDockNode &split) {
  const ImGuiWindow *host = split.HostWindow;
  // ImGui names it under the split's ID in the dock space's window.
  return host != nullptr
             ? ImGui::GetIDWithSeed(
                   "##Splitter", nullptr,
                   ImGui::GetIDWithSeed(static_cast<int>(split.ID), host->ID))
             : 0;
}

/// The left column's width in the window as it is. A drag of its divider counts
/// once let go.
float column_width() {
  const float total = ImGui::GetMainViewport()->WorkSize.x;
  return std::round(ImMax(ui::scale::px(kBrowserMinWidth),
                          ImMin(columns.left, total - columns.right)));
}

bool shows_divider(const ImGuiDockNode *row) {
  return row != nullptr && row->HostWindow != nullptr &&
         row->ChildNodes[0]->IsVisible && row->ChildNodes[1]->IsVisible;
}

/// Whether `id` is a divider that moves the left column: its own in either row,
/// or the one between the rows, pointed at or taken hold of where they meet.
bool moves_column(ImGuiID id) {
  const ImGuiContext &g = *GImGui;
  const ImVec2 at = id == g.ActiveId ? g.IO.MouseClickedPos[0] : g.IO.MousePos;
  const float from_line =
      at.x - ImGui::GetMainViewport()->WorkPos.x - column_width();
  const float reach = g.WindowsBorderHoverPadding;
  const bool at_column =
      from_line >= -reach && from_line <= g.Style.DockingSeparatorSize + reach;
  return id != 0 && std::ranges::any_of(column_rows(), [&](const auto *row) {
           return shows_divider(row) &&
                  (id == divider_id(*row) ||
                   (at_column && row->ParentNode != nullptr &&
                    id == divider_id(*row->ParentNode)));
         });
}

/// How far right ImGui moves the left edge of `node`: to the least width of the
/// groups along it.
float left_edge_limit(const ImGuiDockNode &node) {
  if (node.IsLeafNode()) {
    return node.Rect().Max.x - GImGui->Style.WindowMinSize.x;
  }
  float limit = FLT_MAX;
  for (const ImGuiDockNode *child : node.ChildNodes) {
    if (child->IsVisible) {
      limit = ImMin(limit, left_edge_limit(*child));
      if (node.SplitAxis == ImGuiAxis_X) {
        break;
      }
    }
  }
  return limit;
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

bool light_divider(ImDrawList &draw_list, const ImRect &line,
                   const ImGuiDockNode &split) {
  // ImGui's own delay, for the pointer to cross a divider without lighting it.
  constexpr float kDelay = 0.04f;
  const ImGuiContext &g = *GImGui;
  const auto rows = column_rows();
  const bool column = &split == rows[0] || &split == rows[1];
  const auto is_divider = [&](ImGuiID id) {
    return column ? moves_column(id) : id != 0 && id == divider_id(split);
  };
  const bool held = is_divider(g.ActiveId);
  if (!held && (!is_divider(g.HoveredId) || g.HoveredIdTimer < kDelay)) {
    return false;
  }
  draw_list.AddRectFilled(line.Min, line.Max,
                          ImGui::GetColorU32(ImGuiCol_WindowBg));
  draw_list.AddRectFilled(line.Min, line.Max,
                          ImGui::GetColorU32(held ? ImGuiCol_SeparatorActive
                                                  : ImGuiCol_SeparatorHovered));
  return true;
}

void draw_column_divider() {
  ImRect line(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
  const ImGuiDockNode *shown = nullptr;
  for (const ImGuiDockNode *row : column_rows()) {
    if (shows_divider(row)) {
      line.Add(ImVec2(row->ChildNodes[0]->Rect().Max.x, row->Pos.y));
      line.Add(ImVec2(row->ChildNodes[1]->Pos.x, row->Rect().Max.y));
      shown = row;
    }
  }
  // Lit with ImGui's cursor for the divider between the rows, it moves with
  // that one.
  if (shown != nullptr &&
      light_divider(*shown->HostWindow->DrawList, line, *shown) &&
      ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeNS) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
  }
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
  const ImGuiAxis axis = window_is_narrow() ? ImGuiAxis_Y : ImGuiAxis_X;
  if (axis == footer->SplitAxis) {
    return;
  }

  if (axis == ImGuiAxis_X) {
    read_waveform_share(*footer);
  }
  // The keyboard's area keeps its height: the footer grows by the
  // waveform's when stacking it on top, and gives that back after.
  if (is_below_the_rest(*footer)) {
    set_footer_height(*footer, axis == ImGuiAxis_Y
                                   ? height_with_waveform(footer->SizeRef.y)
                                   : height_without_waveform(*footer));
  }

  footer->SplitAxis = axis;
  // Side by side, fit_columns_to_width gives them their widths.
  for (ImGuiDockNode *part : footer->ChildNodes) {
    part->SizeRef = ImVec2(footer->Size.x, footer->SizeRef.y);
  }
  if (axis == ImGuiAxis_Y) {
    share_footer_height(*footer);
  }
  ImGui::MarkIniSettingsDirty();
}

void fit_footer_to_waveform(bool now) {
  // Whether the waveform was wanted last frame.
  static std::optional<bool> shown;

  // Closed, the window leaves its group but keeps its id, which keeps the
  // group in the tree.
  ImGuiDockNode *footer = split_of(group_of(ui::WAVEFORM_TITLE), 0);
  if (footer == nullptr) {
    return;
  }
  // `now` is the preference, so the footer changes in the frame the
  // waveform first goes or comes, before the dockspace moves anything.
  const bool changed = shown.has_value() && *shown != now;
  shown = now;
  if (!is_below_the_rest(*footer)) {
    return;
  }

  const bool stacked = footer->SplitAxis == ImGuiAxis_Y;
  // No divider leaves it lower than the least height of a window.
  if (footer->SizeRef.y < GImGui->Style.WindowMinSize.y) {
    waveform_share_above = kWaveformShareAbove;
    const float keyboard = ui::scale::px(kFooterHeight);
    set_footer_height(*footer, stacked && now ? height_with_waveform(keyboard)
                                              : keyboard);
    if (stacked) {
      share_footer_height(*footer);
    }
    return;
  }
  // Stacked on the keyboard, the waveform's height comes from the editor
  // and goes back to it: the keyboard keeps its own.
  if (changed && stacked) {
    read_waveform_share(*footer);
    set_footer_height(*footer, now ? height_with_waveform(footer->SizeRef.y)
                                   : height_without_waveform(*footer));
  }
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

  const auto is_held = [&](const ImGuiDockNode *row) {
    return row != nullptr && g.ActiveId == divider_id(*row);
  };
  if (moves_column(g.ActiveId)) {
    const ImGuiDockNode &moved = is_held(waveform) ? *waveform : *read_from;
    // ImGui moves the divider held, and the rest goes along in the same frame.
    // Only once let go do the least widths hold, and does the column close.
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
      const float limit = left_edge_limit(*moved.ChildNodes[1]) - moved.Pos.x -
                          g.Style.DockingSeparatorSize;
      const float left = ImMax(
          ImMin(column_width() + g.IO.MousePos.x - g.IO.MouseClickedPos[0].x,
                limit),
          g.Style.WindowMinSize.x);
      for (ImGuiDockNode *row : {library, waveform}) {
        if (!is_held(row)) {
          give(row, left);
        }
      }
      return;
    }
    const float left = moved.ChildNodes[0]->SizeRef.x;
    if (left < ui::scale::px(kColumnCloseWidth)) {
      column_dragged_shut = true;
      return;
    }
    // Let go where it was, it leaves the widths to go back to as they are.
    if (ImAbs(left - column_width()) >= 1.0f) {
      take(left);
    }
  }
  give(library, column_width());
  give(waveform, column_width());
}

float library_min_width() { return ui::scale::px(kBrowserMinWidth); }

bool take_column_dragged_shut() {
  return std::exchange(column_dragged_shut, false);
}

} // namespace ui::layouts
