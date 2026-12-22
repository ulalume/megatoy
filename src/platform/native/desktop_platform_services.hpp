#pragma once

#include "platform/platform_services.hpp"

class DesktopPlatformServices : public platform::PlatformServicesProvider {
public:
  platform::StdFileSystem &file_system() override;
  std::unique_ptr<AudioTransport> create_audio_transport() override;
  std::unique_ptr<MidiBackend> create_midi_backend() override;

private:
  platform::StdFileSystem file_system_;
};
