#include "platform/path_service.hpp"
#include "support/app.hpp"
#include "support/files.hpp"

#include <filesystem>

namespace {

TEST_CASE("a launch deletes the parsed banks an older version stored") {
  App app;
  const auto settings =
      platform::PathService::preferences_file_path().parent_path();
  std::filesystem::create_directories(settings);
  write_text(settings / "parse_cache.json", "{}");
  write_text(settings / "imgui.ini", "");

  app.services.initialize_app(app.state);
  CHECK(!std::filesystem::exists(settings / "parse_cache.json"));
  CHECK(std::filesystem::exists(settings / "imgui.ini"));
}

} // namespace
