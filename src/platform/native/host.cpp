#include "platform/host.hpp"

namespace platform::host {

void files_written() {}

PageAddress page_address() { return {}; }

void set_page_address(const PageAddress &) {}

bool keeps_settings() { return false; }

std::optional<std::string> read_settings() { return std::nullopt; }

bool write_settings(const std::string &) { return false; }

bool has_keyboard_layout() { return true; }

std::vector<LayoutKey> take_keyboard_layout() { return {}; }

} // namespace platform::host
