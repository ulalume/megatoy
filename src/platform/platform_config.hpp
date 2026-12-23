#pragma once

namespace platform {

#if defined(__EMSCRIPTEN__)
constexpr bool is_web() { return true; }
#else
constexpr bool is_web() { return false; }
#endif

} // namespace platform
