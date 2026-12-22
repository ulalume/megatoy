// The notification service: ordering, lifetimes, the bound, and dismissal.

#include "core/status.hpp"

#include "support/test.hpp"
#include <string>

namespace {

namespace status = megatoy::status;
using status::Severity;

/// The messages belong to the whole process: a case starts and ends with none.
struct EmptyStatus {
  EmptyStatus() { status::clear(); }
  ~EmptyStatus() { status::clear(); }
};

struct FourMessages : EmptyStatus {
  FourMessages() {
    status::info("one");
    status::success("two");
    status::warning("three");
    status::error("four");
  }
};

TEST_CASE("clearing leaves no messages") {
  const FourMessages messages;
  status::clear();
  CHECK(status::entries().empty());
}

TEST_CASE("messages keep their order severity and lifetime") {
  const FourMessages messages;
  const auto entries = status::entries();
  CHECK(entries.size() == 4);
  CHECK(entries[0].message == "one");
  CHECK(entries[0].severity == Severity::Info);
  CHECK(entries[3].message == "four");
  CHECK(entries[3].severity == Severity::Error);

  // Results and hints go quickly, failures stay longer.
  using namespace status::lasts;
  CHECK(entries[0].lasts == kShort);
  CHECK(entries[1].lasts == kShort);
  CHECK(entries[2].lasts == kShort);
  CHECK(entries[3].lasts == kLong);

  // Ids are unique and increasing.
  CHECK(entries[0].id < entries[1].id);
  CHECK(entries[1].id < entries[2].id);
}

TEST_CASE("dismissing removes one message") {
  const FourMessages messages;
  status::dismiss(status::entries()[1].id);
  const auto entries = status::entries();
  CHECK(entries.size() == 3);
  CHECK(entries[0].message == "one");
  CHECK(entries[1].message == "three");

  // Dismissing an unknown id is a no-op.
  status::dismiss(999999);
  CHECK(status::entries().size() == 3);
}

TEST_CASE("the oldest messages go past the bound") {
  const EmptyStatus messages;
  for (int i = 0; i < 150; ++i) {
    status::info("entry " + std::to_string(i));
  }
  const auto entries = status::entries();
  CHECK(entries.size() == 100);
  CHECK(entries.front().message == "entry 50");
  CHECK(entries.back().message == "entry 149");
}

} // namespace
