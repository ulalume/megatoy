#include "platform/path_service.hpp"

#include "core/files.hpp"
#include "core/utf8_utils.hpp"
#include "platform/platform_config.hpp"

#include <SDL3/SDL_filesystem.h>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <system_error>
#include <utility>

namespace platform {

namespace fs = std::filesystem;

static fs::path home_path() {
#if defined(MEGATOY_PLATFORM_WEB)
  return fs::path("/app");
#else
#if defined(_WIN32)
  if (const char *user = std::getenv("USERPROFILE"))
    return user;
  if (const char *appdata = std::getenv("APPDATA"))
    return appdata;
#else
  if (const char *home = std::getenv("HOME"))
    return home;
#endif
  return fs::current_path();
#endif
}

static fs::path config_path(std::string_view filename) {
#if defined(MEGATOY_PLATFORM_WEB)
  return fs::path("/app/config") / filename;
#else
#if defined(_WIN32)
  return home_path() / "megatoy" / filename;
#else
  return home_path() / ".config" / "megatoy" / filename;
#endif
#endif
}

fs::path PathService::builtin_presets_directory() {
#if defined(MEGATOY_PLATFORM_WEB)
  return fs::path("/app/assets/presets");
#else
  // The executable's folder or, in a macOS bundle, Contents/Resources.
  const char *folder = SDL_GetBasePath();
  return megatoy::files::normalize_path((folder != nullptr
                                             ? megatoy::utf8::to_path(folder)
                                             : fs::current_path()) /
                                        "presets");
#endif
}

fs::path PathService::web_storage_root() {
#if defined(MEGATOY_PLATFORM_WEB)
  // Must match the mount point in dist/web_pre.js.
  return fs::path("/megatoy");
#else
  return {};
#endif
}

fs::path PathService::default_documents_directory() {
#if defined(MEGATOY_PLATFORM_WEB)
  return web_storage_root();
#else
  const auto documents = home_path() / "Documents";
  std::error_code ec;
  if (fs::is_directory(documents, ec) && !ec) {
    return documents;
  }
  return home_path();
#endif
}

fs::path PathService::preferences_file_path() {
  return config_path("preferences.json");
}

fs::path PathService::imgui_ini_file_path() { return config_path("imgui.ini"); }

PathService::PathService(fs::path config_root, fs::path builtin_presets) {
  paths_.builtin_presets_root = std::move(builtin_presets);
  if (config_root.empty()) {
#if defined(MEGATOY_PLATFORM_WEB)
    // Inside the persistent mount, unlike the rest of the configuration.
    paths_.builtin_presets_metadata =
        web_storage_root() / ".builtin-presets.json";
#else
    paths_.builtin_presets_metadata = config_path("builtin_presets.json");
#endif
    paths_.preferences_file = preferences_file_path();
    paths_.imgui_ini_file = imgui_ini_file_path();
  } else {
    paths_.builtin_presets_metadata = config_root / "builtin_presets.json";
    paths_.preferences_file = config_root / "preferences.json";
    paths_.imgui_ini_file = config_root / "imgui.ini";
  }
}

bool PathService::ensure_directories() const {
  std::error_code ec;
  fs::create_directories(paths_.preferences_file.parent_path(), ec);
  if (ec) {
    std::cerr << "Failed to create the configuration directory at "
              << paths_.preferences_file.parent_path() << "\n";
    return false;
  }
  return true;
}

} // namespace platform
