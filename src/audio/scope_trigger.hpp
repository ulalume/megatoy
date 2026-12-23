#pragma once

#include <cstddef>

namespace audio {

/// Where in `samples` a scope window starts so that the trace holds still: at a
/// rising zero crossing, or at the newest window when the signal is too quiet
/// or has none. In [0, count - window_size].
std::size_t find_trigger(const float *samples, std::size_t count,
                         std::size_t window_size);

} // namespace audio
