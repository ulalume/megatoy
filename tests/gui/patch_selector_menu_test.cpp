// The Library's context menu, driven through ImGui with a pointer: what it
// starts runs once the tree is drawn, because the tree's rows point into the
// repository's tree and a write to the folder rebuilds it.

#include "gui/components/patch_selector.hpp"
#include "gui/components/patch_tree_view.hpp"
#include "patches/save_controls.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/library_app.hpp"

#include <functional>
#include <imgui.h>
#include <imgui_internal.h>
#include <string>

namespace {

void frame(ui::UiContext &ctx) {
  ImGui::NewFrame();
  ui::render_patch_selector("Library", ctx);
  ImGui::EndFrame();
}

/// The pointer at `pos`, for long enough that what is under it is hovered.
void point_at(ui::UiContext &ctx, const ImVec2 &pos) {
  ImGui::GetIO().AddMousePosEvent(pos.x, pos.y);
  frame(ctx);
  frame(ctx);
}

void click(ui::UiContext &ctx, ImGuiMouseButton button) {
  ImGui::GetIO().AddMouseButtonEvent(button, true);
  frame(ctx);
  ImGui::GetIO().AddMouseButtonEvent(button, false);
  frame(ctx);
  frame(ctx);
}

ImGuiWindow *window_named(const char *part) {
  for (ImGuiWindow *window : GImGui->Windows) {
    if (window->WasActive && std::string(window->Name).find(part) !=
                                 std::string::npos) {
      return window;
    }
  }
  return nullptr;
}

/// Moves the pointer down `window` until `found` says it is where wanted.
bool scan_down(ui::UiContext &ctx, const ImGuiWindow *window,
               const std::function<bool()> &found) {
  const float x = window->Pos.x + window->Size.x * 0.5f;
  for (float y = window->Pos.y + 1.0f; y < window->Pos.y + window->Size.y;
       y += 3.0f) {
    point_at(ctx, ImVec2(x, y));
    if (found()) {
      return true;
    }
  }
  return false;
}

/// Points at the item of `window` that `above` others stand over.
void point_below(ui::UiContext &ctx, const ImGuiWindow *window, int above) {
  CHECK(window != nullptr);
  ImGuiID last = 0;
  CHECK(scan_down(ctx, window, [&]() {
    const ImGuiID hovered = GImGui->HoveredId;
    if (hovered != 0 && hovered != last) {
      last = hovered;
      --above;
    }
    return above < 0;
  }));
}

/// Opens the menu of the tree's row `row` and points at `label` in it.
void point_at_item(ui::UiContext &ctx, int row, const char *label) {
  point_below(ctx, window_named("PresetTree"), row);
  click(ctx, ImGuiMouseButton_Right);
  CHECK(!GImGui->OpenPopupStack.empty());
  ImGuiWindow *menu = GImGui->OpenPopupStack.back().Window;
  CHECK(menu != nullptr);
  const ImGuiID item = menu->GetID(label);
  CHECK(scan_down(ctx, menu, [&]() { return GImGui->HoveredId == item; }));
}

TEST_CASE("duplicate runs once the tree is drawn") {
  LibraryApp app;
  app.add("patches/violin.dmp", 4);

  HeadlessImGui gui;
  ImGui::GetIO().ConfigInputTrickleEventQueue = false;
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  app.state.prefs.show_patch_selector = true;
  AppUi window(app);
  auto &ctx = window.context;

  int asked = 0;
  fake_desktop.on_save_dialog = [&asked] {
    ++asked;
    // Neither the menu nor the tree is being drawn.
    CHECK((ImGui::GetCurrentWindow()->Flags &
           (ImGuiWindowFlags_Popup | ImGuiWindowFlags_ChildWindow)) == 0);
  };
  fake_desktop.choose(app.folder / "viola.dmp");

  ctx.view.library.tree.set_open(app.repository.tree().front().relative_path,
                                 true);
  frame(ctx);
  frame(ctx);

  // The folder's heading is the first row, the patch the next.
  point_at_item(ctx, 1, "Duplicate...");
  CHECK(asked == 0);

  click(ctx, ImGuiMouseButton_Left);
  CHECK(asked == 1);
  CHECK(fake_desktop.offered == app.folder / "violin copy.dmp");
  CHECK(!ctx.view.library.after_tree);
  // The copy's write rebuilt the tree.
  app.expect(R"(
patches/viola.dmp 4
patches/violin.dmp 4
active "viola" 4 patches/viola.dmp
success: Saved patches/viola.dmp
)");
}

TEST_CASE("the menu saves, picks an icon and removes a folder") {
  LibraryApp app;
  app.add("patches/violin.dmp", 4);
  HeadlessImGui gui;
  ImGui::GetIO().ConfigInputTrickleEventQueue = false;
  ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
  app.state.prefs.show_patch_selector = true;
  AppUi window(app);
  auto &ctx = window.context;
  app.open("patches/violin.dmp");
  app.edit(5);
  // Opening the patch opens the folder above it.
  frame(ctx);
  frame(ctx);

  point_at_item(
      ctx, 1,
      patches::save_controls(app.session, app.session.active_document())
          .save_label);
  CHECK(app.session.is_modified());
  click(ctx, ImGuiMouseButton_Left);
  CHECK(!app.session.is_modified());

  point_at_item(ctx, 1, "Icon...");
  click(ctx, ImGuiMouseButton_Left);
  CHECK(ctx.view.library.icon_picker_entry == "patches/violin.dmp");
  CHECK(GImGui->OpenPopupStack.Size == 1);
  // Past the filter and the row that takes the icon away.
  point_below(ctx, GImGui->OpenPopupStack.back().Window, 2);
  CHECK(!app.entry("patches/violin.dmp").metadata);
  click(ctx, ImGuiMouseButton_Left);
  CHECK(app.entry("patches/violin.dmp").metadata);
  CHECK(GImGui->OpenPopupStack.empty());

  point_at_item(ctx, 0, "Remove Folder");
  CHECK(!app.repository.tree().empty());
  click(ctx, ImGuiMouseButton_Left);
  CHECK(app.repository.tree().empty());
  CHECK(!ctx.view.library.after_tree);
}

} // namespace
