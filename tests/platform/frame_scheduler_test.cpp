#include "platform/frame_scheduler.hpp"

#include "support/test.hpp"
#include <chrono>

namespace {

using namespace std::chrono_literals;
using Scheduler = platform::FrameScheduler;

TEST_CASE("recent interaction and live visualization use vsync") {
  const Scheduler::TimePoint start{};
  Scheduler scheduler(start);

  CHECK(scheduler.wait_before_frame(start, false, false) == 0ms);
  scheduler.note_frame_started(start + 500ms);
  CHECK(scheduler.wait_before_frame(start + 500ms, false, true) == 0ms);

  scheduler.note_interaction(start + 1s);
  scheduler.note_frame_started(start + 1s);
  CHECK(scheduler.wait_before_frame(start + 1499ms, false, false) == 0ms);
}

TEST_CASE("idle frames are limited without adding vsync delay") {
  const Scheduler::TimePoint start{};
  Scheduler scheduler(start);
  scheduler.note_frame_started(start + 500ms);

  CHECK(scheduler.wait_before_frame(start + 500ms, false, false) == 67ms);
  CHECK(scheduler.wait_before_frame(start + 517ms, false, false) == 50ms);
  CHECK(scheduler.wait_before_frame(start + 567ms, false, false) == 0ms);
}

TEST_CASE("minimized window uses slowest rate") {
  const Scheduler::TimePoint start{};
  Scheduler scheduler(start);
  scheduler.note_frame_started(start);

  // Minimized takes precedence even if audio is still feeding the waveform.
  CHECK(scheduler.wait_before_frame(start, true, true) == 200ms);
  CHECK(scheduler.wait_before_frame(start + 125ms, true, true) == 75ms);
}

} // namespace

