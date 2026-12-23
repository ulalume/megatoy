#pragma once

#include "audio/audio_transport.hpp"
#include <SDL3/SDL.h>
#include <cstdint>
#include <vector>

/// Desktop audio output: SDL's device thread calls back for exactly the audio
/// it needs.
class SdlAudioTransport : public AudioTransport {
public:
  /// What the device is asked for when the preference is left at 0.
  static constexpr int kDefaultBufferFrames = 384;

  SdlAudioTransport() = default;
  ~SdlAudioTransport() override { stop(); }

  SdlAudioTransport(const SdlAudioTransport &) = delete;
  SdlAudioTransport &operator=(const SdlAudioTransport &) = delete;

  bool start(std::uint32_t sample_rate, RenderCallback callback) override;
  void stop() override;
  void set_buffer_frames(int frames) override { buffer_frames_ = frames; }
  int default_buffer_frames() const override { return kDefaultBufferFrames; }

private:
  bool open(std::uint32_t sample_rate);
  static void SDLCALL render(void *self, SDL_AudioStream *stream,
                             int additional_amount, int total_amount);

  bool subsystem_ = false;
  SDL_AudioStream *stream_ = nullptr;
  RenderCallback callback_;
  std::vector<std::uint8_t> buffer_;
  int buffer_frames_ = 0;
};
