#include "platform/web/web_keyboard_layout.hpp"

#include "platform/web/js_string.hpp"

#include <emscripten.h>
#include <utility>

namespace platform::web {

EM_JS_DEPS(megatoy_keyboard_layout, "$stringToNewUTF8");

// clang-format off
EM_JS(void, megatoy_ask_keyboard_layout, (), {
  var keyboard = navigator.keyboard;
  if (!keyboard || !keyboard.getLayoutMap) return;
  keyboard.getLayoutMap().then(function(map) {
    map.forEach(function(typed, place) {
      if (Array.from(typed).length !== 1) return;
      Module["_megatoy_keyboard_layout_key"](stringToNewUTF8(place),
                                             typed.codePointAt(0));
    });
  }).catch(function() {});
});
// clang-format on

namespace {
std::vector<host::LayoutKey> arrived;
}

extern "C" EMSCRIPTEN_KEEPALIVE void megatoy_keyboard_layout_key(char *place,
                                                                 int typed) {
  arrived.push_back(
      {take_js_string(place).value_or(""), static_cast<char32_t>(typed)});
}

std::vector<host::LayoutKey> take_keyboard_layout() {
  static bool asked = false;
  if (!std::exchange(asked, true)) {
    megatoy_ask_keyboard_layout();
  }
  return std::exchange(arrived, {});
}

} // namespace platform::web
