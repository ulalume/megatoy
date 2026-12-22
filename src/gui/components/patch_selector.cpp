#include "patch_selector.hpp"
#include "gui/app_window.hpp"

#include "app/library_actions.hpp"
#include "gui/areas.hpp"
#include "gui/components/folded_tab_button.hpp"
#include "gui/components/main_menu.hpp"
#include "gui/components/tab_style_button.hpp"
#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#include "patch_selector_shared.hpp"
#include "patch_tree_view.hpp"
#include "platform/platform_config.hpp"

#include "gui/fonts/megatoy_icons.hpp"
#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <string>
#include <utility>

namespace ui {

namespace {

using namespace selector_detail;

const char *add_folder_label() {
  return PreferenceManager::folder_add_is_import() ? "Import Folder..."
                                                   : "Add Folder...";
}

/// Add Folder, a header button at the cursor.
void render_add_folder_button(UiContext &ctx) {
  if (tab_style_button("##add_folder", ICON_MEGATOY_FOLDER_PLUS)) {
    ctx.state.open_add_folder_dialog = true;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", add_folder_label());
  }
}

#if defined(MEGATOY_PLATFORM_WEB)
/// Import Files, a header button at the cursor.
void render_import_files_button(UiContext &ctx) {
  if (tab_style_button("##import_files", ICON_MEGATOY_FILE_PLUS)) {
    app::request_files_import(ctx);
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Import Files...");
  }
}
#endif

/**
 * The buttons at the right end of the header row, its right edge on the
 * tree's below: the search button and the sidebar's, which hides the
 * library; folded, Add Folder and Import Files. Drawn before the row,
 * which is kept clear of them; returns the width they take.
 */
float render_header_end_buttons(UiContext &ctx, bool folded) {
  const ImVec2 row = ImGui::GetCursorScreenPos();
  const float size = ImGui::GetFrameHeight();
  const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
  ImGuiWindow *window = ImGui::GetCurrentWindow();
  const float right = window->WorkRect.Max.x;
  // The left edge of the next button, then of the last one drawn.
  float left = right + window->WindowPadding.x - ui::scale::px(1.0f) + gap;
  const auto next = [&] {
    left -= gap + size;
    ImGui::SetCursorScreenPos(ImVec2(left, row.y));
  };
  if (folded) {
#if defined(MEGATOY_PLATFORM_WEB)
    next();
    render_import_files_button(ctx);
#endif
    next();
    render_add_folder_button(ctx);
  } else {
    next();
    if (tab_style_button("##sidebar", ICON_MEGATOY_SIDEBAR, true)) {
      ctx.state.prefs.show_patch_selector = false;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", LIBRARY_TITLE);
    }
    next();
    render_search_button();
  }
  ImGui::SetCursorScreenPos(row);
  return std::max(0.0f, right - left + ImGui::GetStyle().ItemSpacing.x);
}

/// The search row's band reaches this far below it, before the interface's
/// scale.
constexpr float kHeaderPadding = 2.0f;

void render_tree(UiContext &ctx) {
  // Scrolls on its own, so the filter row above stays in place. It reaches
  // the window's edges; its own padding keeps the rows in from them.
  ImGuiWindow *window = ImGui::GetCurrentWindow();
  const ImRect inner = window->InnerRect;
  const float top = ImGui::GetCursorScreenPos().y;
  ImGui::SetCursorScreenPos(ImVec2(inner.Min.x, top));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,
                      ImVec2(ImGui::GetStyle().WindowPadding.x, 0.0f));
  const bool visible = ImGui::BeginChild(
      "PresetTree", ImVec2(inner.GetWidth(), inner.Max.y - top),
      ImGuiChildFlags_AlwaysUseWindowPadding);
  ImGui::PopStyleVar();
  if (visible) {
    // Folder and file rows alike run to a pixel short of the area's edges:
    // a file row's highlight would otherwise stop half a spacing past a
    // folder row's. Their contents stay in by the padding.
    ImGuiWindow *tree = ImGui::GetCurrentWindow();
    const float right = tree->InnerRect.Max.x - ui::scale::px(1.0f);
    tree->WorkRect.Min.x = tree->InnerRect.Min.x + ui::scale::px(1.0f);
    tree->WorkRect.Max.x = right;
    ImGui::PushClipRect(tree->InnerRect.Min,
                        ImVec2(right, tree->InnerRect.Max.y), false);
    const auto search = library_search();
    const bool rendered =
        render_patch_tree(ctx, search.text_lower, search.stars);
    ImGui::PopClipRect();
    if (!rendered && (!search.text_lower.empty() || search.stars.active())) {
      ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                         "No results for current filters");
    }
  }
  ImGui::EndChild();
}

/**
 * Everything inside the library, whether a window or folded away. Its
 * header row leads with the menu button, Add Folder and, in the browser,
 * Import Files, and ends with search and the sidebar's button, the search
 * row opening below it; folded, the search row itself stands in the header
 * row beside them.
 */
void render_patch_selector_contents(UiContext &ctx, bool folded = false) {
  // The row stands at the window's top, as tall as the editors' tabs beside
  // it, its contents as far in as the folders' below.
  ImGuiWindow *window = ImGui::GetCurrentWindow();
  if (window->DockNode != nullptr || folded) {
    ImGui::SetCursorPosY(0.0f);
  }
  ImGui::PushStyleVarY(ImGuiStyleVar_FramePadding,
                       (tab_height() - ImGui::GetFontSize()) * 0.5f);
  // The row stands on a band of its own, across the whole window and from
  // a pixel above it, under the menu bar's edge, to kHeaderPadding below the
  // row; the tree starts kHeadingGap below that.
  const float header_top = ImGui::GetCursorScreenPos().y;
  const float header_bottom =
      header_top + ImGui::GetFrameHeight() + ui::scale::px(kHeaderPadding);
  window->DrawList->PushClipRect(
      ImVec2(window->Pos.x, window->Pos.y - ui::scale::px(1.0f)),
      ImVec2(window->Pos.x + window->Size.x, window->Pos.y + window->Size.y));
  window->DrawList->AddRectFilled(
      ImVec2(window->Pos.x, header_top - ui::scale::px(1.0f)),
      ImVec2(window->Pos.x + window->Size.x, header_bottom),
      styles::color_u32(styles::MegatoyCol::BrowserHeaderBg));
  window->DrawList->PopClipRect();
  const float work_right = window->WorkRect.Max.x;
  // In the window's header, the row stands clear of the window's buttons;
  // folded, it opens below the header.
  if (!folded) {
    window->WorkRect.Max.x -=
        window_chrome::clear_of_right_buttons(work_right, header_top);
    if (const float inset = window_chrome::clear_of_left_buttons(
            ImGui::GetCursorScreenPos().x, header_top);
        inset > 0.0f) {
      ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x + inset,
                                       ImGui::GetCursorScreenPos().y));
    }
  }
  const float row_left = window->WorkRect.Min.x;
  window->WorkRect.Max.x -= render_header_end_buttons(ctx, folded);
  if (folded) {
    render_search_row();
  } else {
    if (!main_menu_is_native()) {
      render_main_menu_button(ctx, ImGui::GetFrameHeight());
      ImGui::SameLine();
    }
    render_add_folder_button(ctx);
#if defined(MEGATOY_PLATFORM_WEB)
    ImGui::SameLine();
    render_import_files_button(ctx);
#endif
    const float start = ImGui::GetItemRectMax().x;
    // Between the buttons, the header moves the window.
    window_chrome::movable_area(
        ImRect(ImVec2(start, header_top),
               ImVec2(window->WorkRect.Max.x, header_bottom)));
  }
  window->WorkRect.Max.x = work_right;
  ImGui::PopStyleVar();

  // The search row below the header, on a band of the same colour.
  float tree_top = header_bottom + ui::scale::px(kHeadingGap);
  if (!folded && search_row_open()) {
    const float row_top = header_bottom;
    const float row_bottom = row_top + ImGui::GetFrameHeight() +
                             ui::scale::px(kHeaderPadding) * 2.0f;
    window->DrawList->AddRectFilled(
        ImVec2(window->Pos.x, row_top),
        ImVec2(window->Pos.x + window->Size.x, row_bottom),
        styles::color_u32(styles::MegatoyCol::BrowserHeaderBg));
    ImGui::SetCursorScreenPos(
        ImVec2(row_left, row_top + ui::scale::px(kHeaderPadding)));
    render_search_row();
    tree_top = row_bottom + ui::scale::px(kHeadingGap);
  }
  ImGui::SetCursorScreenPos(ImVec2(row_left, tree_top));
  render_tree(ctx);
  if (const auto action = std::exchange(ctx.view.library.after_tree, {})) {
    action();
  }
  render_icon_picker(ctx);
}

/// The folded or closed library's button at the left of the top left
/// editors' tabs, after the menu button; the node it stands in.
std::pair<ImGuiDockNode *, std::optional<FoldedTabButton>>
library_tab_button(UiContext &ctx) {
  ImGuiDockNode *node = layouts::top_left_editor_node();
  if (!main_menu_is_native()) {
    render_main_menu_tab_button(ctx, node);
  }
  return {node, folded_tab_button(node, "##folded_library",
                                  ICON_MEGATOY_SIDEBAR, LIBRARY_TITLE)};
}

/**
 * The library folded into a button at the left of the editors' tabs.
 * It opens the browser as a menu does, over the editor at its least width
 * from the window's left edge, its search row always shown,
 * and leaves it open while patches are chosen so each shows behind it; a
 * click outside closes it.
 */
void render_folded_patch_selector(UiContext &ctx) {
  static const ImGuiID popup_id = ImHashStr("##folded_library");
  static bool open_at_press = false;

  const auto [node, button] = library_tab_button(ctx);
  if (!button) {
    return;
  }
  open_popup_from(*button, popup_id, open_at_press);

  // At the window's left edge, from the bottom of the editors' tab bar.
  const ImGuiViewport *viewport = ImGui::GetMainViewport();
  const ImVec2 below(viewport->Pos.x, node->TabBar != nullptr
                                          ? node->TabBar->BarRect.Max.y
                                          : button->max.y);
  const float bottom = viewport->WorkPos.y + viewport->WorkSize.y;
  ImGui::SetNextWindowPos(below);
  ImGui::SetNextWindowSize(
      ImVec2(layouts::library_min_width(), ImMax(0.0f, bottom - below.y)));
  if (!ImGui::BeginPopupEx(popup_id,
                           ImGuiWindowFlags_NoTitleBar |
                               ImGuiWindowFlags_NoMove |
                               ImGuiWindowFlags_NoResize |
                               ImGuiWindowFlags_NoSavedSettings |
                               ImGuiWindowFlags_NoScrollbar |
                               ImGuiWindowFlags_NoScrollWithMouse)) {
    return;
  }
  ImGui::PushItemFlag(ImGuiItemFlags_AutoClosePopups, false);
  render_patch_selector_contents(ctx, true);
  ImGui::PopItemFlag();
  ImGui::EndPopup();
}

/// The closed library as the same button, a click on which brings
/// the sidebar back.
void render_closed_patch_selector(UiContext &ctx) {
  static bool pressed = false;
  const auto button = library_tab_button(ctx).second;
  if (folded_tab_button_clicked(button, pressed)) {
    ctx.state.prefs.show_patch_selector = true;
  }
}

} // namespace

void render_patch_selector(const char *title, UiContext &ctx) {
  auto &prefs = ctx.state.prefs;
  // Folded on a narrow screen, opened over the editor from its button;
  // closed on a wide one, brought back as the sidebar from it.
  if (layouts::window_is_narrow()) {
    render_folded_patch_selector(ctx);
    return;
  }
  if (layouts::take_library_dragged_shut()) {
    prefs.show_patch_selector = false;
  }
  if (!prefs.show_patch_selector) {
    render_closed_patch_selector(ctx);
    return;
  }

  ImGui::SetNextWindowPos(ui::scale::px(ImVec2(50, 400)),
                          ImGuiCond_FirstUseEver);
  ImGui::SetNextWindowSize(ui::scale::px(ImVec2(350, 500)),
                           ImGuiCond_FirstUseEver);

  areas::keep_in_area(areas::Area::Sidebar, title, ImGuiDockNodeFlags_NoTabBar);
  // Only the tree scrolls; it runs to the bottom edge.
  if (!ui::begin_window(title, &prefs.show_patch_selector,
                        ImGuiWindowFlags_NoScrollbar |
                            ImGuiWindowFlags_NoScrollWithMouse)) {
    ImGui::End();
    return;
  }
  render_patch_selector_contents(ctx);
  ImGui::End();
}

} // namespace ui
