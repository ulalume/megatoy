#include "platform/web/clipboard.hpp"

#include "platform/web/js_string.hpp"

#include <SDL3/SDL.h>
#include <emscripten.h>

namespace platform::web {
namespace {

EM_JS_DEPS(megatoy_clipboard, "$stringToNewUTF8,$UTF8ToString");

// clang-format off
EM_JS(void, megatoy_follow_paste, (), {
  var mac = /^(Mac|iP)/.test(navigator.platform);
  // SDL would take the key, and a browser whose key is taken pastes nothing.
  document.addEventListener("keydown", function(event) {
    if ((mac ? event.metaKey : event.ctrlKey) && !event.shiftKey &&
        !event.altKey && event.key && event.key.toLowerCase() === "v") {
      event.stopPropagation();
    }
  });
  document.addEventListener("paste", function(event) {
    if (event.target instanceof HTMLTextAreaElement) return;
    event.preventDefault();
    Module["_megatoy_pasted"](Module["megatoyCopyRefused"] ? 0 :
        stringToNewUTF8(event.clipboardData.getData("text/plain")));
  });
  // Nothing newer is in the browser's clipboard before the page is left.
  window.addEventListener("blur", function() {
    Module["megatoyCopyRefused"] = false;
  });
});

EM_JS(void, megatoy_write_clipboard, (const char *text), {
  var refused = function() { Module["megatoyCopyRefused"] = true; };
  Module["megatoyCopyRefused"] = false;
  if (navigator.clipboard) {
    navigator.clipboard.writeText(UTF8ToString(text)).catch(refused);
  } else {
    refused();
  }
});
// clang-format on

SDL_WindowID pasted_into = 0;

void push_v(SDL_EventType type, SDL_Keymod modifiers) {
  SDL_Event event{};
  event.type = type;
  event.key.windowID = pasted_into;
  event.key.key = SDLK_V;
  event.key.mod = modifiers;
  event.key.down = type == SDL_EVENT_KEY_DOWN;
  SDL_PushEvent(&event);
}

} // namespace

extern "C" EMSCRIPTEN_KEEPALIVE void megatoy_pasted(char *text) {
  if (const auto pasted = take_js_string(text)) {
    SDL_SetClipboardText(pasted->c_str());
  }
  push_v(SDL_EVENT_KEY_DOWN, SDL_KMOD_LCTRL);
  push_v(SDL_EVENT_KEY_UP, SDL_GetModState());
}

void follow_paste(SDL_Window *window) {
  pasted_into = SDL_GetWindowID(window);
  megatoy_follow_paste();
}

void set_clipboard_text(const char *text) {
  SDL_SetClipboardText(text);
  megatoy_write_clipboard(text);
}

} // namespace platform::web
