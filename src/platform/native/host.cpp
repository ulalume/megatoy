#include "platform/host.hpp"

#if defined(__APPLE__)
#include "audio/core_audio_transport.hpp"
#else
#include "audio/sdl_audio_transport.hpp"
#endif
#include "midi/rtmidi_backend.hpp"

namespace platform::host {

std::unique_ptr<AudioTransport> make_audio_transport() {
#if defined(__APPLE__)
  return std::make_unique<CoreAudioTransport>();
#else
  return std::make_unique<SdlAudioTransport>();
#endif
}

std::unique_ptr<MidiBackend> make_midi_backend() {
  return std::make_unique<RtMidiBackend>();
}

void files_written() {}

std::optional<ym2612::Patch> shared_patch(const ym2612::Patch &) {
  return std::nullopt;
}

void current_patch_changed(const ym2612::Patch &) {}

bool seed_workspace(megatoy::workspace::Workspace &) { return false; }

std::filesystem::path required_workspace_folder() { return {}; }

bool keeps_settings() { return false; }

std::optional<std::string> read_settings() { return std::nullopt; }

bool write_settings(const std::string &) { return false; }

bool has_keyboard_layout() { return true; }

std::vector<LayoutKey> take_keyboard_layout() { return {}; }

} // namespace platform::host
