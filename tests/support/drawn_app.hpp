#pragma once

#include "gui/fonts/icon_font.hpp"
#include "gui/input/history_shortcuts.hpp"
#include "gui/ui_renderer.hpp"
#include "support/app.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/imgui_items.hpp"

#include <initializer_list>
#include <optional>
#include <string_view>

/// The app with its frames built but not shown, and a mouse and keys to use it
/// with. One for each process: the system's menu bar keeps to the first app.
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
  void reset_layout() { window.gui.reset_layout(); }

  /// A frame of the main loop, but for the window.
  void frame() {
    imgui_items().clear();
    window.gui.begin_layout(app.state.prefs.show_waveform);
    ui::handle_history_shortcuts(window.context);
    ui::render_all(window.context);
    window.gui.end_layout();
  }

  void frames(int count) {
    while (count-- > 0) {
      frame();
    }
  }

  /// The `nth` item called `name` in a window whose name has `window` in it, as
  /// the last frame had it.
  std::optional<ImRect> find_item(std::string_view name,
                                  std::string_view window = "",
                                  int nth = 0) const {
    for (const ImGuiItem &item : imgui_items()) {
      if (item.is(name) && item.rect.GetArea() > 0.0f &&
          item.window.find(window) != std::string::npos && nth-- == 0) {
        return item.rect;
      }
    }
    return std::nullopt;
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
};
