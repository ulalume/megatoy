#include "gui/window_chrome.hpp"

#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/components/folded_tab_button.hpp"
#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/tab_bar_lines.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_chrome_platform.hpp"
#include "platform/platform_config.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <imgui_internal.h>
#include <utility>
#include <vector>

namespace ui::window_chrome {

namespace {

/// The header's height, before the interface's scale.
constexpr float kHeaderHeight = 38.0f;

struct Header {
  SDL_Window *window = nullptr;
  bool system_title_bar = false;
} header;

using platform::Caption;

/// The empty parts of the header the app's rows report this frame.
std::vector<ImRect> movable_areas;

constexpr char kLeadingRoom[] = "##system_buttons_room";
constexpr char kStripName[] = "##header_strip";
constexpr char kTrailingRoom[] = "##window_buttons_room";
constexpr char kStretch[] = "##tabs_stretch";

/// The rooms' tabs in the top right group's bar, as last kept.
struct TrailingRooms {
  ImGuiID stretch = 0;
  ImGuiID buttons = 0;
} rooms;

/**
 * Keeps the top right group's tabs in place: the editors', then the room
 * that pushes the rest to the bar's end, then the windows kept at the right
 * such as Preferences, the buttons such as New Patch, and the room for the
 * window's buttons outermost.
 */
void arrange_top_right_tabs() {
  ImGuiDockNode *node = layouts::top_right_node();
  if (node == nullptr || node->TabBar == nullptr) {
    return;
  }
  const auto rank = [](const ImGuiTabItem &tab) {
    if ((tab.Flags & ImGuiTabItemFlags_Leading) != 0) {
      return 0;
    }
    if ((tab.Flags & ImGuiTabItemFlags_Trailing) == 0) {
      return tab.ID == rooms.stretch ? 2 : 1;
    }
    if (tab.ID == rooms.buttons) {
      return 5;
    }
    return tab.Window != nullptr ? 3 : 4;
  };
  ImVector<ImGuiTabItem> &tabs = node->TabBar->Tabs;
  const auto by_rank = [&rank](const ImGuiTabItem &a, const ImGuiTabItem &b) {
    return rank(a) < rank(b);
  };
  if (!std::is_sorted(tabs.begin(), tabs.end(), by_rank)) {
    std::stable_sort(tabs.begin(), tabs.end(), by_rank);
  }
}

bool has_tab_bar(const ImGuiDockNode *node) {
  return node != nullptr && node->TabBar != nullptr && !node->IsNoTabBar() &&
         !node->IsHiddenTabBar();
}

/**
 * The colour of the divider between `left` and `right`, groups side by
 * side, while it is pointed at or held, as ImGui draws it: 0 at rest. ImGui
 * names a divider "##Splitter" under the split group's ID in the dock
 * space's window.
 */
ImU32 divider_color(const ImGuiDockNode &left, const ImGuiDockNode &right) {
  const ImGuiDockNode *split = left.ParentNode;
  while (split != nullptr) {
    const ImGuiDockNode *above = &right;
    while (above != nullptr && above != split) {
      above = above->ParentNode;
    }
    if (above == split) {
      break;
    }
    split = split->ParentNode;
  }
  const ImGuiDockNode *root = split;
  while (root != nullptr && root->ParentNode != nullptr) {
    root = root->ParentNode;
  }
  if (split == nullptr || root == nullptr || root->HostWindow == nullptr) {
    return 0;
  }
  const int split_id = static_cast<int>(split->ID);
  const ImGuiID seed =
      ImHashData(&split_id, sizeof(split_id), root->HostWindow->ID);
  const ImGuiID id = ImHashStr("##Splitter", 0, seed);
  const ImGuiContext &g = *GImGui;
  if (g.ActiveId == id) {
    return ImGui::GetColorU32(ImGuiCol_SeparatorActive);
  }
  if (g.HoveredId == id) {
    return ImGui::GetColorU32(ImGuiCol_SeparatorHovered);
  }
  return 0;
}

bool holds_library(const ImGuiDockNode *node) {
  for (const ImGuiWindow *window : node->Windows) {
    if (areas::area_of(window->Name) == areas::Area::Sidebar) {
      return true;
    }
  }
  return false;
}

/**
 * The strip's look, drawn as the frame ends so it keeps up with the groups
 * below as their dividers move: over each group at the top, the colour of
 * its bar; between them, the room between the areas as the dock space's
 * window shows it, or a divider's colour while it is pointed at or held.
 */
void draw_strip() {
  ImGuiWindow *strip = ImGui::FindWindowByName(kStripName);
  if (strip == nullptr || !strip->Active) {
    return;
  }
  ImDrawList *draw_list = strip->DrawList;
  const float top = strip->Pos.y;
  const float bottom = top + strip->Size.y;
  const ImVec2 min(strip->Pos.x, top);
  const ImVec2 max(strip->Pos.x + strip->Size.x, bottom);
  draw_list->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_WindowBg));
  draw_list->AddRectFilled(
      min, max, styles::color_u32(styles::MegatoyCol::AreaSplitter));
  const auto nodes = layouts::top_nodes();
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const ImGuiDockNode *node = nodes[i];
    const ImU32 color =
        holds_library(node)
            ? styles::color_u32(styles::MegatoyCol::BrowserHeaderBg)
            : ImGui::GetColorU32(tab_bar_lit(*node) ? ImGuiCol_TitleBgActive
                                                    : ImGuiCol_TitleBg);
    draw_list->AddRectFilled(ImVec2(node->Pos.x, top),
                             ImVec2(node->Pos.x + node->Size.x, bottom),
                             color);
    if (i + 1 < nodes.size()) {
      if (const ImU32 lit = divider_color(*node, *nodes[i + 1]); lit != 0) {
        draw_list->AddRectFilled(ImVec2(node->Pos.x + node->Size.x, top),
                                 ImVec2(nodes[i + 1]->Pos.x, bottom), lit);
      }
    }
  }
}


/// The window's buttons, from the header's right end.
float captions_width() {
  if (!is_custom() || !platform::draws_captions()) {
    return 0.0f;
  }
  return platform::caption_width(header.window) * 3.0f;
}

/// Where a top tab bar is empty, between its tabs and the buttons at its
/// right, from the header's top down, and above its tabs: the window moves
/// from there.
void add_empty_tab_bar(const ImGuiDockNode &node, float top,
                       std::vector<ImRect> &drag) {
  const ImGuiTabBar &bar = *node.TabBar;
  const ImGuiID leading_room = ImHashStr(kLeadingRoom);
  float left = bar.BarRect.Min.x;
  float right = bar.BarRect.Max.x;
  for (const ImGuiTabItem &tab : bar.Tabs) {
    if (tab.Width <= 0.0f || tab.ID == rooms.stretch ||
        tab.LastFrameVisible < ImGui::GetFrameCount() - 1) {
      continue;
    }
    const bool trailing = (tab.Flags & ImGuiTabItemFlags_Trailing) != 0;
    const float start =
        bar.BarRect.Min.x +
        (trailing ? trailing_tab_offset(bar, tab) : tab.Offset);
    if (trailing) {
      right = std::min(right, start);
    } else {
      left = std::max(left, start + tab.Width);
    }
  }
  if (right > left) {
    drag.emplace_back(ImVec2(left, top), ImVec2(right, bar.BarRect.Max.y));
  }
  // So does the room above the tabs, across the group.
  drag.emplace_back(ImVec2(node.Pos.x, top),
                    ImVec2(node.Pos.x + node.Size.x,
                           unshown_tab_span(bar.BarRect).top));
  // The room kept for the system's buttons moves the window too, around
  // them.
  if (const ImGuiTabItem *room =
          ImGui::TabBarFindTabByID(const_cast<ImGuiTabBar *>(&bar),
                                   leading_room)) {
    drag.emplace_back(
        ImVec2(bar.BarRect.Min.x + room->Offset, top),
        ImVec2(bar.BarRect.Min.x + room->Offset + room->Width,
               bar.BarRect.Max.y));
  }
}

/// The window's buttons along the header's right, lit under the pointer,
/// and their presses where ImGui takes them.
void draw_captions(const platform::Regions &regions) {
  SDL_Window *window = header.window;
  const bool maximized = platform::is_maximized(window);
  const bool focused =
      (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
  const bool from_imgui = platform::captions_take_imgui_input();

  static Caption held = Caption::None;
  Caption hovered = platform::hovered_caption();
  Caption pressed = platform::pressed_caption();
  const struct {
    Caption caption;
    const ImRect &rect;
  } buttons[] = {{Caption::Minimize, regions.minimize},
                 {Caption::Maximize, regions.maximize},
                 {Caption::Close, regions.close}};
  if (from_imgui) {
    hovered = Caption::None;
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    if (!regions.popup_open) {
      for (const auto &button : buttons) {
        if (button.rect.Contains(mouse)) {
          hovered = button.caption;
        }
      }
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      held = hovered;
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
      const Caption released = held;
      held = Caption::None;
      if (released != Caption::None && released == hovered) {
        switch (released) {
        case Caption::Minimize:
          SDL_MinimizeWindow(window);
          break;
        case Caption::Maximize:
          platform::toggle_maximized(window);
          break;
        case Caption::Close:
          platform::close(window);
          break;
        case Caption::None:
          break;
        }
      }
    }
    pressed = held != Caption::None && held == hovered ? held : Caption::None;
  }

  ImDrawList *draw_list = ImGui::GetForegroundDrawList();
  const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text, focused ? 1.0f : 0.45f);
  for (const auto &button : buttons) {
    const bool lit = hovered == button.caption;
    const bool down = pressed == button.caption;
    ImU32 glyph = text;
    if (button.caption == Caption::Close && (lit || down)) {
      draw_list->AddRectFilled(button.rect.Min, button.rect.Max,
                               down ? IM_COL32(200, 60, 49, 255)
                                    : IM_COL32(196, 43, 28, 255));
      glyph = IM_COL32_WHITE;
    } else if (lit || down) {
      draw_list->AddRectFilled(
          button.rect.Min, button.rect.Max,
          ImGui::GetColorU32(ImGuiCol_Text, down ? 0.14f : 0.08f));
    }
    platform::draw_caption_glyph(draw_list, button.caption, maximized,
                                 button.rect, glyph);
  }
}

} // namespace

namespace platform {

Regions &regions() {
  static Regions value;
  return value;
}

#if !defined(__APPLE__)
bool is_fullscreen(SDL_Window *window) {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
}
#endif

bool is_maximized(SDL_Window *window) {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
}

void toggle_maximized(SDL_Window *window) {
  if (is_maximized(window)) {
    SDL_RestoreWindow(window);
  } else {
    SDL_MaximizeWindow(window);
  }
}

void draw_drawn_caption_glyph(ImDrawList *draw_list, Caption caption,
                              bool maximized, const ImRect &rect,
                              ImU32 color) {
  const float size = std::round(scale::px(10.0f));
  const float stroke = std::max(1.0f, std::round(scale::px(1.0f)));
  const ImVec2 centre(std::round(rect.GetCenter().x),
                      std::round(rect.GetCenter().y));
  const ImVec2 min(centre.x - size * 0.5f, centre.y - size * 0.5f);
  const ImVec2 max(min.x + size, min.y + size);
  switch (caption) {
  case Caption::Minimize:
    draw_list->AddRectFilled(ImVec2(min.x, centre.y),
                             ImVec2(max.x, centre.y + stroke), color);
    break;
  case Caption::Maximize:
    if (maximized) {
      // The window behind, its corner showing above and right of the one
      // in front.
      const float shift = std::round(size * 0.2f);
      draw_list->AddRect(ImVec2(min.x, min.y + shift),
                         ImVec2(max.x - shift, max.y), color, stroke, 0,
                         stroke);
      draw_list->AddLine(ImVec2(min.x + shift, min.y + stroke * 0.5f),
                         ImVec2(max.x - stroke * 0.5f, min.y + stroke * 0.5f),
                         color, stroke);
      draw_list->AddLine(ImVec2(max.x - stroke * 0.5f, min.y),
                         ImVec2(max.x - stroke * 0.5f, max.y - shift),
                         color, stroke);
    } else {
      draw_list->AddRect(min, max, color, stroke, 0, stroke);
    }
    break;
  case Caption::Close:
    draw_list->AddLine(min, max, color, stroke);
    draw_list->AddLine(ImVec2(min.x, max.y), ImVec2(max.x, min.y), color,
                       stroke);
    break;
  case Caption::None:
    break;
  }
}

} // namespace platform

void attach(SDL_Window *window, bool system_title_bar) {
  header.window = window;
  header.system_title_bar = system_title_bar;
  if (platform::can_take_header()) {
    platform::apply(window, !system_title_bar);
  }
}

void use_system_title_bar(bool system_title_bar) {
  if (header.window == nullptr || header.system_title_bar == system_title_bar) {
    return;
  }
  header.system_title_bar = system_title_bar;
  if (platform::can_take_header()) {
    platform::apply(header.window, !system_title_bar);
  }
}

bool is_custom() {
  return header.window != nullptr && !header.system_title_bar &&
         platform::can_take_header() && !platform::is_fullscreen(header.window);
}

namespace {

/// Whether the room above the top tab bars is kept: with the app's header,
/// and always on the web.
bool keeps_strip() { return is_custom() || ::platform::is_web(); }

} // namespace

float strip_height() {
  if (!keeps_strip()) {
    return 0.0f;
  }
  return std::max(0.0f, std::round(scale::px(kHeaderHeight)) -
                            std::round(tab_bar_height()));
}

float header_bottom() {
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  if (!keeps_strip()) {
    return viewport->Pos.y;
  }
  return viewport->Pos.y + strip_height() + tab_bar_height();
}

float clear_of_left_buttons(float x, float y) {
  if (!is_custom() || y >= header_bottom()) {
    return 0.0f;
  }
  const float width = platform::system_buttons_width(header.window);
  return std::max(0.0f, ImGui::GetMainViewport()->Pos.x + width - x);
}

float clear_of_right_buttons(float x, float y) {
  if (!is_custom() || y >= header_bottom()) {
    return 0.0f;
  }
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  return std::max(0.0f, x - (viewport->Pos.x + viewport->Size.x -
                             captions_width()));
}

void begin_frame() {
  const float height = strip_height();
  if (height <= 0.0f) {
    return;
  }
  ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
  // Only keeps the room: what it shows is drawn once the groups below are
  // laid out, in draw_strip.
  ImGui::BeginViewportSideBar(
      kStripName, viewport, ImGuiDir_Up, height,
      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings |
          ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoDocking |
          ImGuiWindowFlags_NoNavFocus | ImGuiWindowFlags_NoInputs);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
  ImGui::End();
}

void keep_leading_room() {
  if (!is_custom()) {
    return;
  }
  const float width = platform::system_buttons_width(header.window);
  ImGuiDockNode *node = layouts::top_left_node();
  if (width <= 0.0f || !has_tab_bar(node)) {
    return;
  }
  // The next button starts where they end, as the library's first one does.
  const float room = ImGui::GetMainViewport()->Pos.x + width -
                     node->TabBar->BarRect.Min.x -
                     ImGui::GetStyle().ItemInnerSpacing.x;
  tab_bar_spacer(node, kLeadingRoom, ImGuiTabItemFlags_Leading, room);
}

void keep_trailing_room() {
  ImGuiDockNode *node = layouts::top_right_node();
  if (!has_tab_bar(node)) {
    rooms = {};
    return;
  }
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  if (const float width = captions_width(); width > 0.0f) {
    const float room = node->Pos.x + node->Size.x -
                       (viewport->Pos.x + viewport->Size.x - width);
    rooms.buttons =
        tab_bar_spacer(node, kTrailingRoom, ImGuiTabItemFlags_Trailing, room);
  } else {
    rooms.buttons = 0;
  }

  // The rest of the bar, so the trailing tabs stand at its end: ImGui puts
  // them right after the others. A little over is taken back from it, the
  // widest tab, when the bar is laid out.
  const ImGuiTabBar &bar = *node->TabBar;
  const float spacing = ImGui::GetStyle().ItemInnerSpacing.x;
  float taken = 0.0f;
  for (const ImGuiTabItem &tab : bar.Tabs) {
    if (tab.ID != rooms.stretch &&
        tab.LastFrameVisible >= ImGui::GetFrameCount() - 1) {
      taken += tab.ContentWidth + spacing;
    }
  }
  const float rest = bar.BarRect.GetWidth() - taken + scale::px(2.0f);
  rooms.stretch = tab_bar_spacer(node, kStretch, ImGuiTabItemFlags_NoReorder,
                                 std::max(1.0f, rest));
}

void movable_area(const ImRect &rect) {
  if (is_custom() && rect.Min.y < header_bottom() && rect.GetWidth() > 0.0f) {
    movable_areas.push_back(rect);
  }
}

void end_frame() {
  arrange_top_right_tabs();
  if (strip_height() > 0.0f) {
    draw_strip();
  }
  platform::Regions &regions = platform::regions();
  regions = {};
  auto reported = std::exchange(movable_areas, {});
  if (!is_custom()) {
    return;
  }
  regions.drag = std::move(reported);
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  regions.header_bottom = header_bottom();
  regions.popup_open = GImGui->OpenPopupStack.Size > 0;
  if (const float strip = strip_height(); strip > 0.0f) {
    regions.drag.emplace_back(viewport->Pos,
                              ImVec2(viewport->Pos.x + viewport->Size.x,
                                     viewport->Pos.y + strip));
  }
  for (const ImGuiDockNode *node : layouts::top_nodes()) {
    if (has_tab_bar(node)) {
      add_empty_tab_bar(*node, viewport->Pos.y, regions.drag);
    }
  }

  if (const float width = captions_width(); width > 0.0f) {
    const float button = width / 3.0f;
    const float right = viewport->Pos.x + viewport->Size.x;
    const float top = viewport->Pos.y;
    regions.close = ImRect(ImVec2(right - button, top),
                           ImVec2(right, regions.header_bottom));
    regions.maximize = ImRect(ImVec2(right - button * 2.0f, top),
                              ImVec2(right - button, regions.header_bottom));
    regions.minimize = ImRect(ImVec2(right - button * 3.0f, top),
                              ImVec2(right - button * 2.0f,
                                     regions.header_bottom));
    draw_captions(regions);
  }
}

void process_event(const SDL_Event &event) {
  if (header.window != nullptr) {
    platform::process_event(header.window, event);
  }
}

} // namespace ui::window_chrome
