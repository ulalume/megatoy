#include "platform/web/web_platform_services.hpp"

#include "platform/web/web_midi_backend.hpp"

namespace platform::web {

platform::StdFileSystem &WebPlatformServices::file_system() {
  return file_system_;
}

std::unique_ptr<MidiBackend> WebPlatformServices::create_midi_backend() {
  return std::make_unique<WebMidiBackend>();
}

} // namespace platform::web
