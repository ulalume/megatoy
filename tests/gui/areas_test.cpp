#include "gui/areas.hpp"
#include "gui/window_title.hpp"
#include "support/headless_imgui.hpp"
#include "support/test.hpp"

#include <imgui_internal.h>

namespace {

/// A window laid out as the default layout lays it: the sidebar at the left,
/// the main area over the footer, and the footer split in two.
struct TestEnvironment : HeadlessImGui {
  ImGuiID root;
  ImGuiID left;
  ImGuiID right;
  ImGuiID main = 0;
  ImGuiID footer_left = 0;
  ImGuiID footer_right = 0;

  TestEnvironment() {
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    root = ImGui::GetMainViewport()->ID;
    ImGui::DockBuilderAddNode(root);
    ImGui::DockBuilderSetNodeSize(root, ImVec2(1000, 800));
    ImGui::DockBuilderSplitNode(root, ImGuiDir_Left, 0.25f, &left, &right);
    ImGuiID footer = 0;
    ImGui::DockBuilderSplitNode(right, ImGuiDir_Down, 0.3f, &footer, &main);
    ImGui::DockBuilderSplitNode(footer, ImGuiDir_Left, 0.2f, &footer_left,
                                &footer_right);
  }

  void dock_side_views() const {
    ImGui::DockBuilderDockWindow(ui::LIBRARY_ID, left);
    ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, footer_left);
    ImGui::DockBuilderDockWindow(ui::SOFT_KEYBOARD_TITLE, footer_right);
    ImGui::DockBuilderDockWindow(ui::PATCH_LAB_TITLE, footer_right);
  }
};

TEST_CASE("every view has its area") {
  using ui::areas::Area;
  using ui::areas::area_of;
  CHECK(area_of(ui::LIBRARY_ID) == Area::Sidebar);
  CHECK(area_of(ui::PREFERENCES_TITLE) == Area::Main);
  CHECK(area_of(ui::patch_editor_window_title("bass", 1)) == Area::Main);
  CHECK(area_of(ui::patch_editor_window_title("bass", 3)) == Area::Main);
  CHECK(area_of(ui::WAVEFORM_TITLE) == Area::FooterLeft);
  CHECK(area_of(ui::SOFT_KEYBOARD_TITLE) == Area::FooterRight);
  CHECK(area_of(ui::PATCH_LAB_TITLE) == Area::FooterRight);
  CHECK(area_of(ui::panel_window_title(
            ui::WAVEFORM_ICON, ui::WAVEFORM_TITLE)) == Area::FooterLeft);
  CHECK(!area_of("Debug##Default").has_value());
}

TEST_CASE("editor names require a complete stable id") {
  for (const auto name : {"Patch Editor", "Patch Editor 2", "Patch Editor 123",
                          "Bass###Patch Editor", "Bass *###Patch Editor 2"}) {
    CHECK(ui::areas::is_editor_window(name));
    CHECK(ui::areas::area_of(name) == ui::areas::Area::Main);
  }
  for (const auto name :
       {"", "Patch Editor ", "Patch Editor -1", "Patch Editor 2x",
        "Patch Editor Help", "Patch Editor2", "patch editor", "Bass###Other",
        "Patch Editor##Tooltip"}) {
    CHECK(!ui::areas::is_editor_window(name));
    CHECK(!ui::areas::area_of(name));
  }
}

TEST_CASE("saved layout accepts main splits and shared side tabs") {
  TestEnvironment env;
  env.dock_side_views();
  CHECK(ui::areas::layout_fits_areas());
  ImGuiID first_main = 0;
  ImGuiID second_main = 0;
  ImGui::DockBuilderSplitNode(env.main, ImGuiDir_Right, 0.5f, &first_main,
                              &second_main);
  ImGui::DockBuilderDockWindow("Warm###Patch Editor", first_main);
  ImGui::DockBuilderDockWindow("Cold###Patch Editor 2", second_main);
  ImGui::DockBuilderDockWindow(ui::PREFERENCES_TITLE, second_main);
  ImGui::DockBuilderDockWindow("Debug", second_main);
  CHECK(ui::areas::layout_fits_areas());
}

TEST_CASE("saved layout rejects mixed areas and separate side tabs") {
  TestEnvironment env;
  env.dock_side_views();
  ImGui::DockBuilderDockWindow(ui::PREFERENCES_TITLE, env.left);
  CHECK(!ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::PREFERENCES_TITLE, env.main);
  CHECK(ui::areas::layout_fits_areas());
  ImGuiID first_footer = 0;
  ImGuiID second_footer = 0;
  ImGui::DockBuilderSplitNode(env.footer_right, ImGuiDir_Right, 0.5f,
                              &first_footer, &second_footer);
  ImGui::DockBuilderDockWindow(ui::SOFT_KEYBOARD_TITLE, first_footer);
  ImGui::DockBuilderDockWindow(ui::PATCH_LAB_TITLE, second_footer);
  CHECK(!ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::PATCH_LAB_TITLE, first_footer);
  CHECK(ui::areas::layout_fits_areas());
}

TEST_CASE("saved layout rejects side views outside the main dockspace") {
  TestEnvironment env;
  env.dock_side_views();
  const ImGuiID floating = ImGui::DockBuilderAddNode(0);
  ImGui::DockBuilderSetNodeSize(floating, ImVec2(300, 200));
  ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, floating);
  CHECK(!ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, env.footer_left);
  CHECK(ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, 0);
  CHECK(!ui::areas::layout_fits_areas());
}

TEST_CASE("saved layout rejects one missing a side view") {
  TestEnvironment env;
  CHECK(!ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::WAVEFORM_TITLE, env.footer_left);
  ImGui::DockBuilderDockWindow(ui::SOFT_KEYBOARD_TITLE, env.footer_right);
  ImGui::DockBuilderDockWindow(ui::PATCH_LAB_TITLE, env.footer_right);
  // Saved under another name, the Library is not this layout's.
  ImGui::DockBuilderDockWindow("Library", env.left);
  CHECK(!ui::areas::layout_fits_areas());
  ImGui::DockBuilderDockWindow(ui::LIBRARY_ID, env.left);
  CHECK(ui::areas::layout_fits_areas());
}

} // namespace

