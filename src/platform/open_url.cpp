#include "platform/open_url.hpp"

#include "core/ascii.hpp"

#include <SDL3/SDL_misc.h>

namespace platform {

void open_url(const std::string &url) {
  const std::string lowered = megatoy::ascii::lower(url);
  if (lowered.starts_with("http://") || lowered.starts_with("https://")) {
    SDL_OpenURL(url.c_str());
  }
}

} // namespace platform
