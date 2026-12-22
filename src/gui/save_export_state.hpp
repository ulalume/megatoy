#pragma once

#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)
#include "gui/patch_save_dialog.hpp"
#include <imgui.h>
#include <optional>
#endif

namespace ui {

struct SaveExportState {
  bool save_as_requested = false;
#if defined(MEGATOY_PLATFORM_WEB)
  /// Raised from outside the editor: the storage dialog belongs to the
  /// window the Save As menu lives in.
  bool save_to_storage_requested = false;

  /// Bottom-left of the button that asked for Save As; the menu opens there.
  /// Unset until one is drawn, and then the menu opens at the pointer.
  std::optional<ImVec2> save_as_menu_anchor;

  /// The browser's Save to Browser Storage dialog.
  PatchSaveDialogState save_as_dialog;
#endif
};

} // namespace ui
