#pragma once

#include "support/test.hpp"

#include <imgui.h>
#include <imgui_internal.h>

/// An ImGui context with no window behind it, in which frames can be begun and
/// ended.
struct HeadlessImGui {
  HeadlessImGui() {
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1600, 900);
    io.DeltaTime = 1.0f / 60.0f;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
  }
  ~HeadlessImGui() { ImGui::DestroyContext(); }
  HeadlessImGui(const HeadlessImGui &) = delete;
  HeadlessImGui &operator=(const HeadlessImGui &) = delete;
};

/// Presses the button `label` of the dialog that `draw` opens, which closes.
template <typename Draw>
void press_in_dialog(const char *label, const Draw &draw) {
  const HeadlessImGui gui;
  const auto frame = [&draw] {
    ImGui::NewFrame();
    draw();
    ImGui::EndFrame();
  };
  for (int drawn = 0; drawn < 4; ++drawn) {
    frame();
  }
  CHECK(!GImGui->OpenPopupStack.empty());
  ImGui::ActivateItemByID(GImGui->OpenPopupStack.back().Window->GetID(label));
  frame();
  CHECK(GImGui->OpenPopupStack.empty());
}
