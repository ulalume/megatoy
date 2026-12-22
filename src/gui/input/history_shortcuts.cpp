#include "history_shortcuts.hpp"
#include "patch_actions.hpp"
#include <imgui.h>

namespace ui {

void handle_history_shortcuts(AppContext &app_context) {
  auto &io = ImGui::GetIO();
  // A control still held is making a change that is not a step to undo yet.
  if (io.WantTextInput || ImGui::IsAnyItemActive()) {
    return;
  }

  const bool primary_modifier = io.KeyCtrl || io.KeySuper;
  if (!primary_modifier) {
    return;
  }

  const bool shift = io.KeyShift;

  if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
    if (shift) {
      patch_actions::redo(app_context);
    } else {
      patch_actions::undo(app_context);
    }
  } else if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
    patch_actions::redo(app_context);
  }
}

} // namespace ui
