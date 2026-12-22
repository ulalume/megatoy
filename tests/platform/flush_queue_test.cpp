#include "platform/web/flush_queue.hpp"
#include "support/test.hpp"

#include <string>
#include <vector>

namespace {

TEST_CASE("one flush at a time") {
  int flushes = 0;
  platform::web::FlushQueue queue([&] { ++flushes; });
  std::vector<std::string> done;
  const auto note = [&](const std::string &name) {
    return [&done, name](bool ok, const std::string &error) {
      done.push_back(name + (ok ? "" : ": " + error));
    };
  };

  queue.request(note("first"));
  CHECK(flushes == 1);
  CHECK(done.empty());

  // Both come too late for the flush running, and share the next.
  queue.request(note("second"));
  queue.request(note("third"));
  CHECK(flushes == 1);
  queue.finished(true, {});
  CHECK((done == std::vector<std::string>{"first"}));
  CHECK(flushes == 2);
  queue.finished(false, "full");
  CHECK((done ==
         std::vector<std::string>{"first", "second: full", "third: full"}));
  CHECK(flushes == 2);

  queue.request(note("fourth"));
  CHECK(flushes == 3);
}

/// What a request does once it is met is in the flush after, not beside it.
TEST_CASE("a request from a finished one") {
  int flushes = 0;
  int met = 0;
  platform::web::FlushQueue queue([&] { ++flushes; });
  queue.request([&](bool, const std::string &) {
    queue.request([&](bool, const std::string &) { ++met; });
    CHECK(flushes == 1);
  });
  queue.finished(true, {});
  CHECK(flushes == 2);
  CHECK(met == 0);
  queue.finished(true, {});
  CHECK(flushes == 2);
  CHECK(met == 1);
}

} // namespace

