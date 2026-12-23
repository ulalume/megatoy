#include "platform/web/local_storage.hpp"

#include "platform/web/js_string.hpp"

#include <emscripten.h>

namespace platform::web {

EM_JS_DEPS(megatoy_local_storage, "$stringToNewUTF8");

// A private window or a blocked site has none, and throws.
// clang-format off
EM_JS(char *, megatoy_read_local_storage, (const char *key), {
  try {
    const value = localStorage.getItem(UTF8ToString(key));
    return value === null ? 0 : stringToNewUTF8(value);
  } catch (error) {
    console.error("localStorage could not be read", error);
    return 0;
  }
});

EM_JS(bool, megatoy_write_local_storage, (const char *key, const char *value), {
  try {
    if (value) {
      localStorage.setItem(UTF8ToString(key), UTF8ToString(value));
    } else {
      localStorage.removeItem(UTF8ToString(key));
    }
    return true;
  } catch (error) {
    console.error("localStorage could not be written", error);
    return false;
  }
});
// clang-format on

std::optional<std::string> read_local_storage(const std::string &key) {
  return take_js_string(megatoy_read_local_storage(key.c_str()));
}

bool write_local_storage(const std::string &key, const std::string &value) {
  return megatoy_write_local_storage(key.c_str(), value.c_str());
}

void remove_local_storage(const std::string &key) {
  megatoy_write_local_storage(key.c_str(), nullptr);
}

} // namespace platform::web
