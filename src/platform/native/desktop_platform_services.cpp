#include "platform/native/desktop_platform_services.hpp"

#include "audio/native_audio_transport.hpp"
#include "midi/rtmidi_backend.hpp"
#include <memory>

platform::StdFileSystem &DesktopPlatformServices::file_system() {
  return file_system_;
}

std::unique_ptr<AudioTransport>
DesktopPlatformServices::create_audio_transport() {
  return make_native_audio_transport();
}

std::unique_ptr<MidiBackend> DesktopPlatformServices::create_midi_backend() {
  return std::make_unique<RtMidiBackend>();
}
