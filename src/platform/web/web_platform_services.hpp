#pragma once

#include "platform/platform_services.hpp"

namespace platform::web {

class WebPlatformServices : public platform::PlatformServicesProvider {
public:
  platform::StdFileSystem &file_system() override;
  std::unique_ptr<MidiBackend> create_midi_backend() override;

private:
  platform::StdFileSystem file_system_;
};

} // namespace platform::web
