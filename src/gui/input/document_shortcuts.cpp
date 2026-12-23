#include "document_shortcuts.hpp"

#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "gui/components/patch_editor.hpp"
#include "gui/window_title.hpp"
#include "platform/platform_config.hpp"
#include <imgui_internal.h>
#include <string_view>

namespace ui {

bool pressed_with_command(ImGuiKey key) {
  const ImGuiIO &io = ImGui::GetIO();
  return !io.WantTextInput && ImGui::GetTopMostPopupModal() == nullptr &&
         (io.KeyCtrl || io.KeySuper) && !io.KeyShift && !io.KeyAlt &&
         ImGui::IsKeyPressed(key, false);
}

#if defined(MEGATOY_PLATFORM_WEB)
void handle_close_shortcut(AppContext &) {}
void handle_new_shortcut(AppContext &) {}
#else
namespace {

/// The View menu's switch for a panel the keyboard can close.
bool *panel_switch(PreferenceManager::UIPreferences &prefs,
                   std::string_view name) {
  if (name == PATCH_LAB_TITLE) {
    return &prefs.show_patch_lab;
  }
  if (name == SOFT_KEYBOARD_TITLE) {
    return &prefs.show_midi_keyboard;
  }
  if (name == WAVEFORM_TITLE) {
    return &prefs.show_waveform;
  }
  return nullptr;
}

} // namespace

void handle_close_shortcut(AppContext &ctx) {
  const ImGuiWindow *focused = GImGui->NavWindow;
  if (!pressed_with_command(ImGuiKey_W) || focused == nullptr) {
    return;
  }
  const std::string_view name = window_id(focused->RootWindow->Name);
  if (bool *shown = panel_switch(ctx.state.prefs, name)) {
    *shown = false;
    return;
  }
  if (name == LIBRARY_ID || patch_editor_has_focus()) {
    app::request_close_document(
        ctx, ctx.services.patch_session.active_document_id());
  }
}

void handle_new_shortcut(AppContext &ctx) {
  if (pressed_with_command(ImGuiKey_N)) {
    app::new_patch(ctx);
  }
}
#endif

} // namespace ui
