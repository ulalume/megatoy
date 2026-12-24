#include "platform/host.hpp"

#include "platform/web/js_string.hpp"
#include "platform/web/local_storage.hpp"
#include "platform/web/storage.hpp"

#include <emscripten.h>

namespace platform::host {

EM_JS_DEPS(megatoy_host, "$stringToNewUTF8");

// clang-format off
EM_JS(char *, megatoy_page_query, (), {
  return stringToNewUTF8(location.search);
});

EM_JS(char *, megatoy_page_note, (), {
  return typeof history.state === "string" ? stringToNewUTF8(history.state) : 0;
});

EM_JS(void, megatoy_set_page_address, (const char *query, const char *note), {
  query = UTF8ToString(query);
  note = UTF8ToString(note);
  if (query !== location.search || note !== (history.state || "")) {
    history.replaceState(note, "", location.pathname + query + location.hash);
  }
});
// clang-format on

namespace {
constexpr const char *kSettingsKey = "megatoy_preferences";
}

void files_written() { web::request_storage_persist(); }

PageAddress page_address() {
  return {web::take_js_string(megatoy_page_query()).value_or(""),
          web::take_js_string(megatoy_page_note()).value_or("")};
}

void set_page_address(const PageAddress &address) {
  megatoy_set_page_address(address.query.c_str(), address.note.c_str());
}

bool keeps_settings() { return true; }

std::optional<std::string> read_settings() {
  return web::read_local_storage(kSettingsKey);
}

bool write_settings(const std::string &text) {
  return web::write_local_storage(kSettingsKey, text);
}

bool has_keyboard_layout() { return false; }

} // namespace platform::host
