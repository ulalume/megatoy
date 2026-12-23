#include "platform/file_manager.hpp"

#include "core/utf8_utils.hpp"

#include <SDL3/SDL_process.h>
#include <SDL3/SDL_properties.h>
#include <iostream>
#include <string>
#include <system_error>

namespace platform {

void reveal_in_file_manager(const std::filesystem::path &path) {
  const auto properties = SDL_CreateProperties();
  // Not waited for, by this process or by the system.
  SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN,
                         true);
#if defined(_WIN32)
  // Explorer reads its command line by rules of its own.
  auto shown = path;
  const std::string command = "explorer.exe /select,\"" +
                              megatoy::utf8::from_path(shown.make_preferred()) +
                              "\"";
  SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_CMDLINE_STRING,
                        command.c_str());
#else
#if defined(__APPLE__)
  const std::string shown = path.string();
  const char *arguments[] = {"open", "-R", shown.c_str(), nullptr};
#else
  // xdg-open would open a file in the app for it, so it is given the folder.
  std::error_code ec;
  const std::string shown =
      (std::filesystem::is_directory(path, ec) ? path : path.parent_path())
          .string();
  const char *arguments[] = {"xdg-open", shown.c_str(), nullptr};
#endif
  SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                         arguments);
#endif
  if (auto *process = SDL_CreateProcessWithProperties(properties)) {
    SDL_DestroyProcess(process);
  } else {
    std::cerr << "Could not open the file manager: " << SDL_GetError() << "\n";
  }
  SDL_DestroyProperties(properties);
}

} // namespace platform
