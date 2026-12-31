#include "core/files.hpp"
#include "support/files.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <filesystem>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace {

bool replace_bytes(const fs::path &path, std::uint8_t byte) {
  return megatoy::files::write_through_temporary(
      path, [&](const fs::path &temporary) {
        return megatoy::files::write_bytes(temporary, {byte});
      });
}

TEST_CASE("a file is replaced only by a whole one") {
  const TempDir dir;
  const auto file = dir / "file";
  CHECK(replace_bytes(file, 1));
  CHECK(!megatoy::files::write_through_temporary(file,
                                                 [](const fs::path &temporary) {
                                                   write_bytes(temporary, {2});
                                                   return false;
                                                 }));
  CHECK(megatoy::files::read_bytes(file) == std::vector<std::uint8_t>{1});
  CHECK(std::distance(fs::directory_iterator(file.parent_path()), {}) == 1);
}

#if !defined(_WIN32)
TEST_CASE("replacing a file keeps the link to it and its permissions") {
  const TempDir dir;
  const auto file = dir / "elsewhere" / "file";
  const auto link = dir / "link";
  write_bytes(file, {1});
  fs::create_symlink(fs::path("elsewhere") / "file", link);
  const auto permissions = fs::perms::owner_read | fs::perms::owner_write;
  fs::permissions(file, permissions);

  CHECK(replace_bytes(link, 2));
  CHECK(fs::is_symlink(link));
  CHECK(fs::status(file).permissions() == permissions);
  CHECK(megatoy::files::read_bytes(file) == std::vector<std::uint8_t>{2});
  CHECK(std::distance(fs::directory_iterator(file.parent_path()), {}) == 1);
}
#endif

} // namespace
