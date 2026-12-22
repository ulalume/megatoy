#include "resource_manager.hpp"

#include <SDL3/SDL.h>

#include <filesystem>
#include <iostream>
#include <memory>

#include "embedded_assets_registry.hpp"
#include "gui/image/texture_utils.hpp"

ResourceManager &ResourceManager::instance() {
  static ResourceManager instance;
  return instance;
}

ResourceManager::ResourceManager() { register_embedded_resources(); }

const EmbeddedResource *
ResourceManager::get_resource(const std::string &name) const {
  auto it = resources_.find(name);
  if (it != resources_.end()) {
    return &it->second;
  }
  return nullptr;
}

const EmbeddedResource *
ResourceManager::get_resource(const std::filesystem::path &path) const {
  return get_resource(path.generic_string());
}

bool ResourceManager::load_texture_from_resource(const std::string &name,
                                                 unsigned int &texture_id,
                                                 int &width, int &height,
                                                 bool smooth) {
  const auto *resource = get_resource(name);
  if (!resource) {
    std::cerr << "Embedded resource not found: " << name << '\n';
    return false;
  }

  using Surface = std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)>;
  const Surface image(
      SDL_LoadPNG_IO(SDL_IOFromConstMem(resource->data, resource->size), true),
      SDL_DestroySurface);
  // SDL leaves no padding between the rows of a 32-bit surface.
  const Surface rgba(
      image ? SDL_ConvertSurface(image.get(), SDL_PIXELFORMAT_RGBA32) : nullptr,
      SDL_DestroySurface);
  if (!rgba) {
    std::cerr << "Failed to load embedded image: " << name << " ("
              << SDL_GetError() << ")\n";
    return false;
  }
  width = rgba->w;
  height = rgba->h;

  GLuint gl_texture_id = 0;
  if (!gfx::create_texture_from_rgba(
          static_cast<const std::uint8_t *>(rgba->pixels), width, height,
          gl_texture_id, smooth)) {
    std::cerr << "Failed to create OpenGL texture for: " << name << '\n';
    return false;
  }

  texture_id = gl_texture_id;
  return true;
}

bool ResourceManager::has_resource(const std::string &name) const {
  return resources_.find(name) != resources_.end();
}

bool ResourceManager::has_resource(const std::filesystem::path &path) const {
  return has_resource(path.generic_string());
}

void ResourceManager::register_embedded_resources() {
  for (const auto &entry : embedded_assets::resource_registry) {
    EmbeddedResource resource;
    resource.data = entry.second.data;
    resource.size = entry.second.size;
    resource.name = entry.first;
    resources_[entry.first] = resource;
  }

  std::cout << "Registered " << resources_.size() << " embedded resources\n";
}
