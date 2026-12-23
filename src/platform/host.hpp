#pragma once

// What the app asks of whatever it runs in, the desktop or a browser page,
// where the two differ and the caller should not have to know which.

#include <optional>
#include <string>
#include <vector>

namespace platform::host {

/// Files in the workspace were written. A host whose storage is only
/// flushed on request flushes it.
void files_written();

/// The query of the page's address; empty, and not kept, outside a page.
std::string page_query();
void set_page_query(const std::string &query);

/// True when the host keeps the settings itself instead of in a file.
bool keeps_settings();
std::optional<std::string> read_settings();
bool write_settings(const std::string &text);

/// A key of the keyboard's layout: its place by the name browsers give it
/// ("KeyA"), and the character it types.
struct LayoutKey {
  std::string place;
  char32_t typed = 0;
};

/// True when SDL has the keyboard's layout from the system. Where it has
/// not, the layout is come to know of key by key.
bool has_keyboard_layout();

/// The keys of the keyboard's layout the host has come to know of since the
/// last call. A host that leaves the layout to SDL gives none; nor do some
/// browsers, or a page inside another without leave.
std::vector<LayoutKey> take_keyboard_layout();

} // namespace platform::host
