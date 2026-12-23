#include "history_shortcuts.hpp"
#include "app/document_actions.hpp"
#include <imgui.h>
#include <imgui_internal.h>

namespace ui {

void handle_history_shortcuts(AppContext &app_context) {
  const auto &io = ImGui::GetIO();
  // A control still held is making a change that is not a step to undo yet.
  if (io.WantTextInput || ImGui::IsAnyItemActive() ||
      ImGui::GetTopMostPopupModal() != nullptr ||
      !(io.KeyCtrl || io.KeySuper)) {
    return;
  }
  const bool z = ImGui::IsKeyPressed(ImGuiKey_Z, false);
  if (z && !io.KeyShift) {
    app::undo(app_context);
  } else if (z || ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
    app::redo(app_context);
  }
}

} // namespace ui
