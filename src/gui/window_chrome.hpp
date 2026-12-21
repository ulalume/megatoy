#pragma once

#include <imgui.h>
#include <imgui_internal.h>

struct SDL_Window;
union SDL_Event;

/**
 * The window's header: with the app's own, the system's title bar goes and
 * the dock space's top row takes its place, the window's own buttons beside
 * it; with the system's, the title bar stays above the window as it is.
 */
namespace ui::window_chrome {

/// Takes over the window's header unless `system_title_bar`. Call once the
/// window exists.
void attach(SDL_Window *window, bool system_title_bar);

/// Switches between the app's header and the system's title bar.
void use_system_title_bar(bool system_title_bar);

/// Whether the app draws the header now: not with the system's title bar,
/// nor while the window fills the screen.
bool is_custom();

/// The room above the dock space's tab bars that makes the header as tall
/// as the system's buttons want; 0 while the header is not the app's,
/// except on the web.
float strip_height();

/// The header's bottom, in the window's coordinates.
float header_bottom();

/// How far content standing at (`x`, `y`) has to move right to clear the
/// system's buttons at the header's left.
float clear_of_left_buttons(float x, float y);

/// Before the dock space each frame: the room above its tab bars.
void begin_frame();

/// Keeps room among the top tab bars for the window's buttons. Called before
/// the other buttons there are drawn, so this room stays outermost.
void keep_leading_room();
/// The same at the right end, called after the other buttons there, and
/// the room that keeps the trailing tabs at the top right group's end.
void keep_trailing_room();

/// Takes `rect`, part of the header the app leaves empty, as moving the
/// window this frame.
void movable_area(const ImRect &rect);

/// Once the windows are drawn: where the header can move the window, and
/// the window's buttons over it.
void end_frame();

/// How far content ending at (`x`, `y`) has to move left to clear the
/// window's buttons at the header's right.
float clear_of_right_buttons(float x, float y);

/// Sees each of the window's events, for what the system leaves the app to
/// do with presses on the header.
void process_event(const SDL_Event &event);

} // namespace ui::window_chrome
