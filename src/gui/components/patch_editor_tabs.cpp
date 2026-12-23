#include "patch_editor_tabs.hpp"

#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "common.hpp"
#include "gui/app_window.hpp"
#include "gui/components/centred_glyph.hpp"
#include "gui/components/folded_tab_button.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "patches/instrument_icons.hpp"

#include <algorithm>
#include <cfloat>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ui {
namespace {

/// The glyph of the patch's instrument icon, or the none icon.
const char *document_icon(const patches::PatchSession &session,
                          const patches::PatchDocument &document) {
  return patches::instrument_icons::glyph(
      patches::icon_of(session.document_entry(document)));
}

/// The document's name with its icon in front, as its tab shows it.
std::string document_tab_label(const patches::PatchSession &session,
                               const patches::PatchDocument &document) {
  return std::string(document_icon(session, document)) + " " +
         document_label(document);
}

/// A row of the list of the editors' tabs: an open document, or Preferences
/// when no document is given.
struct ListedTab {
  std::optional<patches::DocumentId> document;
  ImGuiWindow *window = nullptr;
  const char *icon = nullptr;
  float icon_scale = 1.0f;
  bool icon_muted = false;
  std::string name;
  bool active = false;
  bool preview = false;
  bool modified = false;
  bool closable = false;
  /// The dock node it stands in and its place there.
  const ImGuiDockNode *node = nullptr;
  int order = 0;
};

/// The Preferences window.
ImGuiWindow *preferences_window() {
  static const std::string id = panel_window_id(PREFERENCES_TITLE);
  return ImGui::FindWindowByName(id.c_str());
}

/// The open documents and Preferences in the order their tabs show: dock
/// node by dock node from the top left, then along each node's tabs.
std::vector<ListedTab> tabs_in_order(UiContext &ctx) {
  const auto &session = ctx.services.patch_session;
  std::vector<ListedTab> tabs;
  for (const auto &document : session.documents()) {
    const char *icon = document_icon(session, *document);
    // The icon muted, as the browser shows it, for a patch without one.
    tabs.push_back({.document = document->id(),
                    .window = ImGui::FindWindowByName(
                        document_window_title(ctx, *document).c_str()),
                    .icon = icon,
                    .icon_scale = ui::kPatchRowIconScale,
                    .icon_muted = std::string_view(icon) ==
                                  patches::instrument_icons::none_glyph(),
                    .name = document_label(*document),
                    .active = document->id() == session.active_document_id(),
                    .preview = !document->pinned(),
                    .modified = document->is_modified(),
                    .closable = session.can_close_document(document->id())});
  }
  if (ImGuiWindow *window = preferences_window()) {
    tabs.push_back({.window = window,
                    .icon = PREFERENCES_ICON,
                    .name = PREFERENCES_TITLE});
  }
  for (ListedTab &tab : tabs) {
    ImGuiDockNode *node =
        tab.window != nullptr ? tab.window->DockNode : nullptr;
    tab.node = node;
    if (node != nullptr && node->TabBar != nullptr) {
      if (ImGuiTabItem *item =
              ImGui::TabBarFindTabByID(node->TabBar, tab.window->TabId)) {
        tab.order = ImGui::TabBarGetTabOrder(node->TabBar, item);
      }
    }
  }
  std::stable_sort(tabs.begin(), tabs.end(),
                   [](const ListedTab &a, const ListedTab &b) {
                     if (a.node == b.node) {
                       return a.order < b.order;
                     }
                     if (a.node == nullptr || b.node == nullptr) {
                       return b.node == nullptr;
                     }
                     if (a.node->Pos.y != b.node->Pos.y) {
                       return a.node->Pos.y < b.node->Pos.y;
                     }
                     if (a.node->Pos.x != b.node->Pos.x) {
                       return a.node->Pos.x < b.node->Pos.x;
                     }
                     return a.node->ID < b.node->ID;
                   });
  return tabs;
}

/// How far a row's name starts from its left: the icon with the frame
/// padding on either side.
float listed_name_offset() {
  return ui::patch_row_icon_width() + ImGui::GetStyle().FramePadding.x * 2.0f;
}

/**
 * A close button filling the square `bb`, its cross as large as ImGui's own
 * close button draws it.
 */
bool square_close_button(ImGuiID id, const ImRect &bb) {
  if (!ImGui::ItemAdd(bb, id)) {
    return false;
  }
  bool hovered = false;
  bool held = false;
  const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  if (hovered) {
    draw_list->AddRectFilled(bb.Min, bb.Max,
                             ImGui::GetColorU32(held ? ImGuiCol_ButtonActive
                                                     : ImGuiCol_ButtonHovered));
  }
  const ImU32 cross = ImGui::GetColorU32(ImGuiCol_Text);
  const ImVec2 centre = bb.GetCenter();
  const float x = centre.x - 0.5f;
  const float y = centre.y - 0.5f;
  const float extent = ImGui::GetFontSize() * 0.5f * 0.7071f - 1.0f;
  const float thickness = ui::scale::px(1.0f);
  draw_list->AddLine(ImVec2(x - extent, y - extent),
                     ImVec2(x + extent, y + extent), cross, thickness);
  draw_list->AddLine(ImVec2(x - extent, y + extent),
                     ImVec2(x + extent, y - extent), cross, thickness);
  return pressed;
}

/// One row of the list, as a patch row of the browser, its close button the
/// mark of unsaved changes until the pointer is over the row. True when the
/// row is chosen; `close` is set when its close button is pressed.
bool listed_row_selectable(const ListedTab &row, float width, bool &close) {
  const ImGuiStyle &style = ImGui::GetStyle();
  const float height = ui::patch_row_height();
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, 0.0f);
  const bool chosen =
      ImGui::Selectable("##row", row.active, ImGuiSelectableFlags_AllowOverlap,
                        ImVec2(width, height));
  ImGui::PopStyleVar();
  const ImVec2 max(pos.x + width, pos.y + height);

  if (row.preview) {
    push_preview_label_style();
  }
  const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
  const float icon_left = pos.x + style.FramePadding.x;
  draw_centred_glyph(row.icon, ImVec2(icon_left, pos.y),
                     ImVec2(icon_left + ui::patch_row_icon_width(), max.y),
                     row.icon_muted ? ImGui::GetColorU32(styles::color(
                                          styles::MegatoyCol::TextMuted))
                                    : text,
                     row.icon_scale);
  // Cut short when the row has no room for all of it.
  const ImVec2 name_pos(pos.x + listed_name_offset(),
                        pos.y + (height - ImGui::GetTextLineHeight()) * 0.5f);
  const float name_end = max.x - height - style.ItemInnerSpacing.x;
  const ImVec2 name_size = ImGui::CalcTextSize(row.name.c_str());
  ImGui::PushStyleColor(ImGuiCol_Text, text);
  ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), name_pos,
                            ImVec2(name_end, name_pos.y + name_size.y),
                            name_end, row.name.c_str(), nullptr, &name_size);
  ImGui::PopStyleColor();
  if (row.preview) {
    pop_preview_label_style();
  }

  // The close button a square as tall as the row, at its right end.
  const ImRect end(ImVec2(max.x - height, pos.y), max);
  if (row.modified &&
      (!row.closable || !ImGui::IsMouseHoveringRect(pos, max))) {
    ImGui::RenderBullet(ImGui::GetWindowDrawList(), end.GetCenter(), text);
  } else if (row.closable) {
    close = square_close_button(ImGui::GetID("##close"), end);
  }
  return chosen;
}

/// A button at the left of the editors' tabs listing every open patch and
/// Preferences, those the bar has no room for too.
void render_open_patches_button(UiContext &ctx, ImGuiDockNode *node) {
  static const ImGuiID popup_id = ImHashStr("##open_patches");
  static bool open_at_press = false;
  const auto button =
      folded_tab_button(node, "##open_patches", ICON_MEGATOY_ANGLE_DOWN,
                        "Open Patches", /*filled=*/false);
  if (!button) {
    return;
  }
  open_popup_from(*button, popup_id, open_at_press);

  const ImVec2 below(button->min.x, button->max.y);
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const float bottom = viewport->WorkPos.y + viewport->WorkSize.y;
  ImGui::SetNextWindowPos(below);
  ImGui::SetNextWindowSizeConstraints(
      ImVec2(0.0f, 0.0f), ImVec2(FLT_MAX, ImMax(0.0f, bottom - below.y)));
  // The rows reach within 2 px of the popup's edges.
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(ui::scale::px(2.0f), ui::scale::px(2.0f)));
  const bool open =
      ImGui::BeginPopupEx(popup_id, ImGuiWindowFlags_AlwaysAutoResize |
                                        ImGuiWindowFlags_NoTitleBar |
                                        ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleVar();
  if (!open) {
    return;
  }
  const auto tabs = tabs_in_order(ctx);
  float name_width = 0.0f;
  for (const auto &tab : tabs) {
    name_width = ImMax(name_width, ImGui::CalcTextSize(tab.name.c_str()).x);
  }
  // Every row as wide as the widest name, as far as the screen's right
  // edge allows.
  const float room = viewport->WorkPos.x + viewport->WorkSize.x - below.x -
                     ImGui::GetCurrentWindow()->WindowPadding.x * 2.0f;
  const float width =
      ImMin(listed_name_offset() + name_width +
                ImGui::GetStyle().ItemInnerSpacing.x + ui::patch_row_height(),
            room);
  for (const auto &tab : tabs) {
    ImGui::PushID(tab.document ? static_cast<int>(*tab.document) : -1);
    bool close = false;
    const bool chosen = listed_row_selectable(tab, width, close);
    ImGui::PopID();
    if (tab.document) {
      if (close) {
        app::request_close_document(ctx, *tab.document);
      } else if (chosen) {
        app::activate_document(ctx, *tab.document);
        app::reveal_document(ctx, *tab.document);
      }
    } else if (chosen && tab.window != nullptr) {
      bring_window_forward(tab.window);
      ImGui::FocusWindow(tab.window);
    }
  }
  ImGui::EndPopup();
}

} // namespace

std::string document_window_title(UiContext &ctx,
                                  const patches::PatchDocument &document) {
  return patch_editor_window_title(
      document_tab_label(ctx.services.patch_session, document),
      ctx.view.document_ui(document.id()).window_slot);
}

void push_preview_label_style() {
  ImGui::PushStyleColor(
      ImGuiCol_Text,
      color_with_alpha_vec4(ImGui::GetStyleColorVec4(ImGuiCol_Text), 0.5f));
}

void pop_preview_label_style() { ImGui::PopStyleColor(); }

bool bring_window_forward(ImGuiWindow *window) {
  if (ImGuiDockNode *node = window->DockNode) {
    if (node->TabBar == nullptr) {
      return node->Windows.Size <= 1;
    }
    node->TabBar->NextSelectedTabId = window->TabId;
    return true;
  }
  if (window->DockId != 0) {
    return false;
  }
  ImGui::BringWindowToDisplayFront(window);
  return true;
}

void render_patch_editor_tab_buttons(UiContext &ctx) {
  render_open_patches_button(ctx, layouts::top_left_editor_node());

  // A new patch from the window's top right, as the folder icon adds a
  // folder at the right of the browser's search row.
  static bool new_patch_pressed = false;
  const auto new_patch = tab_bar_button(
      layouts::top_right_node(), "##new_patch", ICON_MEGATOY_PLUS, "New Patch",
      ImGuiTabItemFlags_Trailing, unshown_tab_height());
  if (folded_tab_button_clicked(new_patch, new_patch_pressed)) {
    app::new_patch(ctx);
  }
}

} // namespace ui
