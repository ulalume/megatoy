// Fingers driving the mouse, over a row that can be dragged elsewhere and a
// slider.

#include "gui/input/touch.hpp"
#include "support/test.hpp"

#include <chrono>
#include <imgui.h>
#include <imgui_internal.h>

namespace {

namespace touch = ui::touch;
using std::chrono::milliseconds;

constexpr milliseconds kFrame{20};
std::chrono::steady_clock::time_point now;

struct Screen {
  ImVec2 row;
  ImVec2 slider;
  float value = 0.0f;
  float scroll = 0.0f;
  int clicks = 0;
  bool menu = false;
  bool dragging = false;

  Screen() {
    touch::clock_now = [] { return now; };
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(400, 300);
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    frame();
    frame();
  }
  ~Screen() {
    ImGui::DestroyContext();
    touch::clock_now = std::chrono::steady_clock::now;
  }

  void frame() {
    now += kFrame;
    ImGui::GetIO().DeltaTime = std::chrono::duration<float>(kFrame).count();
    touch::before_new_frame();
    ImGui::NewFrame();
    touch::drag_to_scroll();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(400, 300));
    ImGui::Begin("Window");
    if (ImGui::Selectable("Row")) {
      ++clicks;
    }
    row = middle();
    if (ImGui::IsItemActive() && ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload("ROW", "row", 3);
      ImGui::EndDragDropSource();
    }
    dragging = ImGui::GetDragDropPayload() != nullptr;
    if (ImGui::BeginPopupContextItem("Menu")) {
      menu = true;
      ImGui::EndPopup();
    }
    ImGui::SliderFloat("Slider", &value, 0.0f, 1.0f);
    slider = middle();
    ImGui::Dummy(ImVec2(10, 1000));
    scroll = ImGui::GetScrollY();
    ImGui::End();
    ImGui::Render();
  }

  void frames_for(milliseconds time) {
    for (milliseconds passed{0}; passed < time; passed += kFrame) {
      frame();
    }
  }

private:
  static ImVec2 middle() {
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    return ImVec2(min.x + 60.0f, (min.y + max.y) * 0.5f);
  }
};

TEST_CASE("a long press lifted opens the menu") {
  Screen screen;
  touch::finger_down(1, screen.row);
  screen.frames_for(milliseconds(560));
  touch::finger_up(1);
  screen.frames_for(milliseconds(160));
  CHECK(screen.menu);
  CHECK(screen.clicks == 0);
}

TEST_CASE("a press moved down scrolls") {
  Screen screen;
  touch::finger_down(1, screen.row);
  screen.frames_for(milliseconds(240));
  touch::finger_moved(1, ImVec2(screen.row.x, screen.row.y - 40.0f));
  screen.frame();
  screen.frame();
  CHECK(!screen.dragging);
  CHECK(screen.scroll > 0.0f);
  touch::finger_up(1);
  screen.frames_for(milliseconds(160));
  CHECK(screen.clicks == 0);
}

TEST_CASE("a long press drags the row") {
  Screen screen;
  touch::finger_down(1, screen.row);
  screen.frames_for(milliseconds(560));
  touch::finger_moved(1, ImVec2(screen.row.x, screen.row.y + 60.0f));
  screen.frame();
  screen.frame();
  CHECK(screen.dragging);
  CHECK(screen.scroll == 0.0f);
  touch::finger_up(1);
  screen.frames_for(milliseconds(160));
}

TEST_CASE("a slider is dragged at once") {
  Screen screen;
  touch::finger_down(1, screen.slider);
  screen.frames_for(milliseconds(240));
  const float pressed = screen.value;
  touch::finger_moved(1, ImVec2(screen.slider.x + 60.0f, screen.slider.y));
  screen.frame();
  screen.frame();
  CHECK(screen.value > pressed);
  touch::finger_up(1);
  screen.frames_for(milliseconds(160));
}

} // namespace
