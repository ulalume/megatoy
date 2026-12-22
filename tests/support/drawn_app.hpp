#pragma once

#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/fonts/icon_font.hpp"
#include "gui/input/history_shortcuts.hpp"
#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/tab_bar_lines.hpp"
#include "gui/ui_renderer.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#include "support/app.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/imgui_items.hpp"

#include <initializer_list>
#include <utility>

/// The app with its frames built but not shown, and a mouse and keys to use it
/// with. One for each process: ui::render_all keeps to the first app it draws.
class DrawnApp {
public:
  explicit DrawnApp(ImVec2 size) {
    auto &io = ImGui::GetIO();
    io.DisplaySize = size;
    io.ConfigFlags |=
        ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    ImGui::GetCurrentContext()->TestEngineHookItems = true;
    ui::init_icon_font();
    app.services.preference_manager.set_show_builtin_presets(false);
    app.state.prefs = app.services.preference_manager.ui_preferences();
    window.gui.apply_ui_scale(1.0f);
  }

  App app;
  AppUi window{app};
  HeadlessImGui imgui;

  /// Docks the windows where they are at first, from the next frame.
  void reset_layout() { lay_out_ = true; }

  /// What GuiManager and the main loop do for a frame, but for the window.
  void frame() {
    imgui_items().clear();
    ImGui::NewFrame();
    auto &prefs = app.state.prefs;
    ui::layouts::fit_footer_to_width();
    ui::layouts::fit_footer_to_waveform(prefs.show_waveform);
    ui::layouts::fit_sidebar_to_width();
    ui::areas::close_empty_main_group();
    ui::window_chrome::begin_frame();
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ui::push_window_tab_padding();
    ImGui::PushStyleColor(
        ImGuiCol_Border,
        ui::styles::color(ui::styles::MegatoyCol::AreaSplitter));
    ui::dock_space_over_viewport(viewport->ID, viewport);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    const bool lay_out = std::exchange(lay_out_, false);
    if (lay_out) {
      ImGui::DockBuilderRemoveNode(viewport->ID);
      ImGui::DockBuilderAddNode(viewport->ID, ImGuiDockNodeFlags_DockSpace);
      ImGui::DockBuilderSetNodeSize(viewport->ID, viewport->Size);
      ui::layouts::build_default_layout(viewport->ID);
      ImGui::DockBuilderFinish(viewport->ID);
    }
    ui::areas::refuse_outer_docking(viewport->ID);

    ui::handle_history_shortcuts(window.context);
    ui::render_all(window.context);
    app.services.preference_manager.set_ui_preferences(prefs);
    if (lay_out) {
      ImGui::SetWindowFocus(
          ui::panel_window_id(ui::PATCH_EDITOR_TITLE).c_str());
    }
    ui::finish_tab_bars();
    ImGui::Render();
  }

  void frames(int count) {
    while (count-- > 0) {
      frame();
    }
  }

  void point_at(ImVec2 position) {
    ImGui::GetIO().AddMousePosEvent(position.x, position.y);
    frame();
  }

  void hold(bool down, ImGuiMouseButton button = ImGuiMouseButton_Left) {
    ImGui::GetIO().AddMouseButtonEvent(button, down);
    frame();
  }

  void drag(ImVec2 from, ImVec2 to) {
    point_at(from);
    hold(true);
    point_at(ImVec2((from.x + to.x) * 0.5f, (from.y + to.y) * 0.5f));
    point_at(to);
    hold(false);
    frame();
  }

  /// Presses `key` and lets it go, with `modifiers` held.
  void press(ImGuiKey key, std::initializer_list<ImGuiKey> modifiers = {}) {
    auto &io = ImGui::GetIO();
    for (const bool down : {true, false}) {
      for (const auto modifier : modifiers) {
        io.AddKeyEvent(modifier, down);
      }
      io.AddKeyEvent(key, down);
      frame();
    }
    frame();
  }

private:
  bool lay_out_ = true;
};
