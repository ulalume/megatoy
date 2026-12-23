#include "audio/sdl_audio_transport.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <utility>

namespace {
/// Stereo, 16 bits.
constexpr int kFrameBytes = 4;
constexpr std::size_t kReservedPeriods = 4;
} // namespace

bool SdlAudioTransport::start(std::uint32_t sample_rate,
                              RenderCallback callback) {
  if (stream_ != nullptr) {
    return true;
  }
  callback_ = std::move(callback);
  subsystem_ = SDL_InitSubSystem(SDL_INIT_AUDIO);
  if (subsystem_ && open(sample_rate)) {
    return true;
  }
  std::cerr << "Failed to start SDL audio: " << SDL_GetError() << std::endl;
  stop();
  return false;
}

bool SdlAudioTransport::open(std::uint32_t sample_rate) {
  // SDL's own choice is 1024 frames, some 23 ms at 44.1 kHz. SetHint leaves
  // the SDL_AUDIO_DEVICE_SAMPLE_FRAMES environment variable above it.
  SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES,
              std::to_string(buffer_frames_ > 0 ? buffer_frames_
                                                : kDefaultBufferFrames)
                  .c_str());

  const SDL_AudioSpec spec{SDL_AUDIO_S16, 2, static_cast<int>(sample_rate)};
  stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec,
                                      &SdlAudioTransport::render, this);
  if (stream_ == nullptr) {
    return false;
  }

  // Before the device calls back: its thread has no time to allocate.
  SDL_AudioSpec device{};
  int device_frames = 0;
  if (SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream_), &device,
                               &device_frames)) {
    std::cout << "SDL audio device: " << device.freq << " Hz, "
              << device.channels << " channels, " << device_frames
              << " frames\n";
    buffer_.resize(static_cast<std::size_t>(std::max(device_frames, 0)) *
                   kReservedPeriods * kFrameBytes);
  }
  return SDL_ResumeAudioStreamDevice(stream_);
}

void SdlAudioTransport::stop() {
  // Render is not running once this returns.
  SDL_DestroyAudioStream(std::exchange(stream_, nullptr));
  if (std::exchange(subsystem_, false)) {
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
  }
  callback_ = nullptr;
  buffer_.clear();
}

void SDLCALL SdlAudioTransport::render(void *self, SDL_AudioStream *stream,
                                       int additional_amount,
                                       int total_amount) {
  auto &transport = *static_cast<SdlAudioTransport *>(self);
  const int required = std::max(
      total_amount - SDL_GetAudioStreamAvailable(stream), additional_amount);
  if (required <= 0) {
    return;
  }
  const int frames = (required + kFrameBytes - 1) / kFrameBytes;
  const auto bytes = static_cast<std::uint32_t>(frames * kFrameBytes);
  // Only for a device that asks for more than it said.
  if (bytes > transport.buffer_.size()) {
    transport.buffer_.resize(bytes);
  }
  const auto produced = transport.callback_(bytes, transport.buffer_.data());
  if (produced > 0 && !SDL_PutAudioStreamData(stream, transport.buffer_.data(),
                                              static_cast<int>(produced))) {
    std::cerr << "SDL_PutAudioStreamData failed: " << SDL_GetError()
              << std::endl;
  }
}

std::unique_ptr<AudioTransport> make_audio_transport() {
  return std::make_unique<SdlAudioTransport>();
}
