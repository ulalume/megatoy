#pragma once

#include <imgui.h>
#include <imgui_internal.h>
#include <vector>

struct SDL_Window;
union SDL_Event;

/// What each system does for ui::window_chrome.
namespace ui::window_chrome::platform {

/// The window's own buttons, where the app draws them.
enum class Caption { None, Minimize, Maximize, Close };

/// Where the header lies this frame, in the window's coordinates, for the
/// system to tell a press that moves the window from one the app takes.
struct Regions {
  float header_bottom = 0.0f;
  std::vector<ImRect> drag;
  ImRect minimize;
  ImRect maximize;
  ImRect close;
  /// Whether a popup is open, over which nothing moves the window.
  bool popup_open = false;
};
Regions &regions();

/// Whether the system can give its header to the app at all.
bool can_take_header();

/// Puts the window in the style asked.
void apply(SDL_Window *window, bool custom);

/// Whether the window fills the screen, leaving no header to draw.
bool is_fullscreen(SDL_Window *window);

/// The room the system's own buttons take at the header's left; 0 where the
/// app draws them.
float system_buttons_width(SDL_Window *window);

/// Whether the app draws the minimize, maximize and close buttons, and
/// whether ImGui takes their presses; otherwise the system reports them.
bool draws_captions();
bool captions_take_imgui_input();

/// The button under the pointer and the one held down, as the system saw
/// them, where it reports them.
Caption hovered_caption();
Caption pressed_caption();

/// The width of a button and its glyph's size, in the window's coordinates.
float caption_width(SDL_Window *window);

/// Draws a button's glyph in the middle of `rect`, as the system does.
void draw_caption_glyph(ImDrawList *draw_list, Caption caption,
                        bool maximized, const ImRect &rect, ImU32 color);

/// The glyphs drawn in lines, for a system without a font of its own for
/// them.
void draw_drawn_caption_glyph(ImDrawList *draw_list, Caption caption,
                              bool maximized, const ImRect &rect,
                              ImU32 color);

bool is_maximized(SDL_Window *window);
void minimize(SDL_Window *window);
void toggle_maximized(SDL_Window *window);
void close(SDL_Window *window);

/// Sees each of the window's events.
void process_event(SDL_Window *window, const SDL_Event &event);

} // namespace ui::window_chrome::platform
