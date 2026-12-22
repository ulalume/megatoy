#pragma once

#include <imgui.h>

namespace gfx {

/// 0 when there is no texture to be had. Sampled nearest-neighbour unless
/// `smooth`, which filters linearly for a picture drawn at a size other than
/// its own.
ImTextureID create_texture_from_rgba(const void *pixels, int width, int height,
                                     bool smooth);

} // namespace gfx
