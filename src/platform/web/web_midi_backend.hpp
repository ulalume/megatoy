#pragma once

#include "midi/midi_backend.hpp"
#include <memory>

namespace platform::web {

/// WebMIDI, which the page has to be allowed first.
std::unique_ptr<MidiBackend> make_midi_backend();

} // namespace platform::web
