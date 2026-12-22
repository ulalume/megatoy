#include "support/fake_desktop.hpp"

#include "platform/open_url.hpp"
#include "platform/trash.hpp"

#include <optional>
#include <string>
#include <system_error>
#include <vector>

FakeDesktop fake_desktop;

namespace fs = std::filesystem;

namespace platform::trash {

bool available() { return fake_desktop.trash != FakeDesktop::Trash::Missing; }

const char *name() { return "Bin"; }

std::optional<fs::path> move_to_trash(const fs::path &path) {
  if (!available() || fake_desktop.trash == FakeDesktop::Trash::Refuses) {
    return std::nullopt;
  }
  fs::create_directories(fake_desktop.bin);
  const auto in_bin = fake_desktop.bin / path.filename();
  fs::rename(path, in_bin);
  return fake_desktop.trash == FakeDesktop::Trash::KeepsPlaceSecret ? fs::path()
                                                                    : in_bin;
}

bool put_back(const fs::path &in_trash, const fs::path &path) {
  std::error_code failure;
  fs::rename(in_trash, path, failure);
  std::error_code still_in_use;
  fs::remove(fake_desktop.bin, still_in_use);
  return !failure;
}

} // namespace platform::trash

namespace platform::file_dialog {

bool initialize() { return true; }
void shutdown() {}

DialogResult pick_folder(const fs::path &, fs::path &selected_path) {
  selected_path = fake_desktop.chosen;
  return fake_desktop.result;
}

DialogResult save_file(const fs::path &default_dir, const std::string &stem,
                       const std::vector<FileFilter> &filters,
                       fs::path &selected_path) {
  fake_desktop.offered =
      default_dir / (stem + "." + filters.front().extensions.front());
  if (fake_desktop.on_save_dialog) {
    fake_desktop.on_save_dialog();
  }
  selected_path = fake_desktop.chosen;
  return fake_desktop.result;
}

} // namespace platform::file_dialog

void platform::open_url(const std::string &) {}
