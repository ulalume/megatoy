#pragma once

#include "gui/components/patch_editor.hpp"

namespace ui {
struct UiContext;
}

namespace ui::renderer_detail {

/// References and callbacks for windows, retained for one UiContext.
struct FrameContexts {
  explicit FrameContexts(UiContext &ctx);
  FrameContexts(const FrameContexts &) = delete;
  FrameContexts &operator=(const FrameContexts &) = delete;

  UiContext *owner;
  PatchEditorContext patch_editor;
};

} // namespace ui::renderer_detail
