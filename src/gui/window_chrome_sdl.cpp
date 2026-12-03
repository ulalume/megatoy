#include "gui/window_chrome_platform.hpp"

#include "gui/ui_scale.hpp"
#include "platform/platform_config.hpp"

#include <SDL3/SDL.h>

namespace ui::window_chrome::platform {

namespace {

/// How far in from the window's edges a press resizes it, before the
/// interface's scale.
constexpr float kResizeBorder = 6.0f;

/// The longest gap between two presses on the header taken as one double
/// press, in milliseconds.
constexpr Uint64 kDoubleClickMs = 400;

/// What the last press was found to be on.
SDL_HitTestResult last_hit = SDL_HITTEST_NORMAL;

SDL_HitTestResult find_hit(SDL_Window *window, const SDL_Point *point) {
  // Filling the screen, the window has no edges to resize nor header to move
  // it by.
  if (is_fullscreen(window)) {
    return SDL_HITTEST_NORMAL;
  }
  const ImVec2 at(static_cast<float>(point->x), static_cast<float>(point->y));
  if (!is_maximized(window)) {
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    const float border = scale::px(kResizeBorder);
    const bool left = at.x < border;
    const bool right = at.x >= static_cast<float>(width) - border;
    const bool top = at.y < border;
    const bool bottom = at.y >= static_cast<float>(height) - border;
    if (top && left) {
      return SDL_HITTEST_RESIZE_TOPLEFT;
    }
    if (top && right) {
      return SDL_HITTEST_RESIZE_TOPRIGHT;
    }
    if (bottom && left) {
      return SDL_HITTEST_RESIZE_BOTTOMLEFT;
    }
    if (bottom && right) {
      return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
    }
    if (top) {
      return SDL_HITTEST_RESIZE_TOP;
    }
    if (bottom) {
      return SDL_HITTEST_RESIZE_BOTTOM;
    }
    if (left) {
      return SDL_HITTEST_RESIZE_LEFT;
    }
    if (right) {
      return SDL_HITTEST_RESIZE_RIGHT;
    }
  }
  const Regions &header = regions();
  if (header.popup_open || at.y >= header.header_bottom ||
      header.minimize.Contains(at) || header.maximize.Contains(at) ||
      header.close.Contains(at)) {
    return SDL_HITTEST_NORMAL;
  }
  for (const ImRect &rect : header.drag) {
    if (rect.Contains(at)) {
      return SDL_HITTEST_DRAGGABLE;
    }
  }
  return SDL_HITTEST_NORMAL;
}

SDL_HitTestResult hit_test(SDL_Window *window, const SDL_Point *point,
                           void *) {
  last_hit = find_hit(window, point);
  return last_hit;
}

} // namespace

bool can_take_header() { return megatoy::platform::is_desktop(); }

void apply(SDL_Window *window, bool custom) {
  SDL_SetWindowBordered(window, !custom);
  SDL_SetWindowHitTest(window, custom ? hit_test : nullptr, nullptr);
}

bool is_fullscreen(SDL_Window *window) {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
}

float system_buttons_width(SDL_Window *) { return 0.0f; }

bool draws_captions() { return true; }
bool captions_take_imgui_input() { return true; }
Caption hovered_caption() { return Caption::None; }
Caption pressed_caption() { return Caption::None; }

float caption_width(SDL_Window *) { return scale::px(46.0f); }

void draw_caption_glyph(ImDrawList *draw_list, Caption caption,
                        bool maximized, const ImRect &rect, ImU32 color) {
  draw_drawn_caption_glyph(draw_list, caption, maximized, rect, color);
}

bool is_maximized(SDL_Window *window) {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0;
}

void minimize(SDL_Window *window) { SDL_MinimizeWindow(window); }

void toggle_maximized(SDL_Window *window) {
  if (is_maximized(window)) {
    SDL_RestoreWindow(window);
  } else {
    SDL_MaximizeWindow(window);
  }
}

void close(SDL_Window *window) {
  SDL_Event event{};
  event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  event.window.windowID = SDL_GetWindowID(window);
  SDL_PushEvent(&event);
}

void process_event(SDL_Window *window, const SDL_Event &event) {
  // The system moves the window from a press on the header, and says so;
  // two in quick succession maximize it or put it back.
  static Uint64 last_press = 0;
  if (event.type != SDL_EVENT_WINDOW_HIT_TEST ||
      event.window.windowID != SDL_GetWindowID(window) ||
      last_hit != SDL_HITTEST_DRAGGABLE) {
    return;
  }
  const Uint64 now = SDL_GetTicks();
  if (last_press != 0 && now - last_press <= kDoubleClickMs) {
    last_press = 0;
    toggle_maximized(window);
  } else {
    last_press = now;
  }
}

} // namespace ui::window_chrome::platform
