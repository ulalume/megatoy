#pragma once

#include <imgui.h>

namespace ui {

/// An embedded picture; no texture when it could not be loaded.
struct Picture {
  ImTextureID texture{};
  ImVec2 size;
};

/// See gfx::create_texture_from_rgba for `smooth`.
Picture load_picture(const char *name, bool smooth = true);

/// The app's icon, loaded once; 0 when it could not be.
ImTextureID app_icon();

} // namespace ui
