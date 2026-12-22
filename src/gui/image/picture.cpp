#include "gui/image/picture.hpp"

#include "embedded_assets_registry.hpp"
#include "gui/image/texture_utils.hpp"

#include <SDL3/SDL.h>
#include <iostream>
#include <memory>

namespace ui {

Picture load_picture(const char *name, bool smooth) {
  using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
  const auto &file = embedded_assets::resource_registry.at(name);
  const Surface image(
      SDL_LoadPNG_IO(SDL_IOFromConstMem(file.data, file.size), true),
      SDL_DestroySurface);
  // SDL leaves no padding between the rows of a 32-bit surface.
  const Surface rgba(
      image ? SDL_ConvertSurface(image.get(), SDL_PIXELFORMAT_RGBA32) : nullptr,
      SDL_DestroySurface);
  if (!rgba) {
    std::cerr << "Failed to load embedded image: " << name << " ("
              << SDL_GetError() << ")\n";
    return {};
  }
  return {gfx::create_texture_from_rgba(rgba->pixels, rgba->w, rgba->h, smooth),
          ImVec2(static_cast<float>(rgba->w), static_cast<float>(rgba->h))};
}

ImTextureID app_icon() {
  static const ImTextureID icon =
      load_picture("images/app_icon.png", false).texture;
  return icon;
}

} // namespace ui
