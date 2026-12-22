#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace platform::web {

/**
 * Runs one flush of the browser's storage at a time. Two together would each
 * walk a tree the other leaves open to change while it waits. A request made
 * during a flush may be for a change that flush has gone past, so it is met by
 * the next one, which any number of requests share.
 */
class FlushQueue {
public:
  using Done = std::function<void(bool ok, const std::string &error)>;

  /// `start` begins a flush, and finished() is called once it is over.
  explicit FlushQueue(std::function<void()> start) : start_(std::move(start)) {}

  void request(Done done) {
    waiting_.push_back(std::move(done));
    if (!flushing_) {
      start();
    }
  }

  void finished(bool ok, const std::string &error) {
    // Still flushing to a request made from here, so that the next flush
    // begins with what all of them have changed.
    for (const auto &done : std::exchange(running_, {})) {
      done(ok, error);
    }
    flushing_ = false;
    if (!waiting_.empty()) {
      start();
    }
  }

private:
  void start() {
    flushing_ = true;
    running_ = std::exchange(waiting_, {});
    start_();
  }

  std::function<void()> start_;
  std::vector<Done> waiting_;
  std::vector<Done> running_;
  bool flushing_ = false;
};

} // namespace platform::web
