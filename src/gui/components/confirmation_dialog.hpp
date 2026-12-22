#pragma once

#include "app/state.hpp"
#include "patches/patch_document.hpp"
#include <functional>

namespace ui {

struct ConfirmationDialogContext {
  AppState::ConfirmationState &state;
  AppState::DangerConfirmationState &danger_state;
  AppState::TextPromptState &text_prompt_state;
  AppState::NewPatchPromptState &new_patch_prompt_state;
  /// Close a document without saving it.
  std::function<void(patches::DocumentId)> discard_and_close;
  /// Save a document, then close it once it has nothing left unsaved.
  std::function<void(patches::DocumentId)> save_and_close;
  /// Keep a document open after its close was cancelled, with its tab in
  /// front again.
  std::function<void(patches::DocumentId)> keep_open;
  std::function<void()> confirm_exit;
  /// Save a document, then exit once nothing is left unsaved.
  std::function<void(patches::DocumentId)> save_and_exit;
};

void render_confirmation_dialog(ConfirmationDialogContext &context);

} // namespace ui
