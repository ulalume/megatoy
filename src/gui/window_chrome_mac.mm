#include "gui/window_chrome_platform.hpp"

#include <AppKit/AppKit.h>
#include <SDL3/SDL.h>

namespace ui::window_chrome::platform {

namespace {

NSWindow *ns_window(SDL_Window *window) {
  return (__bridge NSWindow *)SDL_GetPointerProperty(
      SDL_GetWindowProperties(window), SDL_PROP_WINDOW_COCOA_WINDOW_POINTER,
      nullptr);
}

bool custom_header = false;

/// Whether `point`, in `window`'s coordinates, is on one of its own buttons.
bool on_system_button(NSWindow *window, NSPoint point) {
  for (const NSWindowButton kind :
       {NSWindowCloseButton, NSWindowMiniaturizeButton, NSWindowZoomButton}) {
    NSButton *button = [window standardWindowButton:kind];
    if (button != nil && ![button isHidden] &&
        NSPointInRect([button convertPoint:point fromView:nil],
                      [button bounds])) {
      return true;
    }
  }
  return false;
}

/// A double press on the header does what the system's settings say a
/// double press on a title bar does.
void act_on_double_click(NSWindow *window) {
  NSString *action = [[NSUserDefaults standardUserDefaults]
      stringForKey:@"AppleActionOnDoubleClick"];
  if ([action isEqualToString:@"Minimize"]) {
    [window performMiniaturize:nil];
  } else if (![action isEqualToString:@"None"]) {
    [window performZoom:nil];
  }
}

/// Where the event falls in the header: on the window's own buttons, on the
/// empty header that moves the window, or on the app's rows there.
enum class HeaderSpot { Outside, SystemButton, Movable, App };

/// How far in from the window's edges, and from its top corners each way,
/// the system's resizing reaches.
constexpr float kResizeEdge = 3.0f;
constexpr float kResizeCorner = 16.0f;

HeaderSpot header_spot(NSWindow *window, NSEvent *event) {
  const NSPoint point = [event locationInWindow];
  const Regions &header = regions();
  const NSSize size = [[window contentView] bounds].size;
  const ImVec2 at(static_cast<float>(point.x),
                  static_cast<float>(size.height - point.y));
  if (at.x < 0.0f || at.y < 0.0f ||
      at.x >= static_cast<float>(size.width) || at.y >= header.header_bottom) {
    return HeaderSpot::Outside;
  }
  if (on_system_button(window, point)) {
    return HeaderSpot::SystemButton;
  }
  // Along the window's edges and round its corners the system resizes it.
  const float right = static_cast<float>(size.width) - at.x;
  if (at.y < kResizeEdge || at.x < kResizeEdge || right < kResizeEdge ||
      (at.y < kResizeCorner &&
       (at.x < kResizeCorner || right < kResizeCorner))) {
    return HeaderSpot::Outside;
  }
  if (!header.popup_open) {
    for (const ImRect &rect : header.drag) {
      if (rect.Contains(at)) {
        return HeaderSpot::Movable;
      }
    }
  }
  return HeaderSpot::App;
}

/**
 * Presses on the header, before the title bar takes them: on its empty
 * parts they move the window, as on a title bar; on the app's rows there
 * they go to the app, with the drags and releases that follow.
 */
void watch_header_presses(NSWindow *window) {
  static id monitor = nil;
  if (monitor != nil) {
    return;
  }
  static bool forwarding = false;
  static bool double_clicked = false;
  __weak NSWindow *watched = window;
  const NSEventMask mask =
      NSEventMaskLeftMouseDown | NSEventMaskLeftMouseDragged |
      NSEventMaskLeftMouseUp | NSEventMaskRightMouseDown |
      NSEventMaskRightMouseDragged | NSEventMaskRightMouseUp |
      NSEventMaskMouseMoved;
  monitor = [NSEvent
      addLocalMonitorForEventsMatchingMask:mask
                                   handler:^NSEvent *(NSEvent *event) {
                                     NSWindow *target = watched;
                                     if (target == nil) {
                                       return event;
                                     }
                                     NSView *app = [target contentView];
                                     const NSEventType type = [event type];
                                     // What follows a press passed to the
                                     // app goes there too, wherever it
                                     // lands.
                                     if (forwarding) {
                                       switch (type) {
                                       case NSEventTypeLeftMouseDragged:
                                         [app mouseDragged:event];
                                         return nil;
                                       case NSEventTypeRightMouseDragged:
                                         [app rightMouseDragged:event];
                                         return nil;
                                       case NSEventTypeLeftMouseUp:
                                         forwarding = false;
                                         [app mouseUp:event];
                                         return nil;
                                       case NSEventTypeRightMouseUp:
                                         forwarding = false;
                                         [app rightMouseUp:event];
                                         return nil;
                                       default:
                                         break;
                                       }
                                     }
                                     // The title bar acts on a double click
                                     // as the button comes up, so the release
                                     // of one acted on here stays here.
                                     if (double_clicked &&
                                         (type == NSEventTypeLeftMouseUp ||
                                          type == NSEventTypeLeftMouseDown)) {
                                       double_clicked = false;
                                       if (type == NSEventTypeLeftMouseUp) {
                                         return nil;
                                       }
                                     }
                                     if ([event window] != target) {
                                       return event;
                                     }
                                     // The title bar keeps the pointer's
                                     // moves over it from the app, which
                                     // takes a press where it saw the
                                     // pointer last.
                                     if (type == NSEventTypeMouseMoved) {
                                       if (custom_header &&
                                           header_spot(target, event) !=
                                               HeaderSpot::Outside) {
                                         [app mouseMoved:event];
                                       }
                                       return event;
                                     }
                                     const bool left =
                                         type == NSEventTypeLeftMouseDown;
                                     const bool right =
                                         type == NSEventTypeRightMouseDown;
                                     if (!custom_header || (!left && !right) ||
                                         ([target styleMask] &
                                          NSWindowStyleMaskFullScreen) != 0) {
                                       return event;
                                     }
                                     switch (header_spot(target, event)) {
                                     case HeaderSpot::Outside:
                                     case HeaderSpot::SystemButton:
                                       return event;
                                     case HeaderSpot::Movable:
                                       if (!left) {
                                         return event;
                                       }
                                       if ([event clickCount] == 2) {
                                         double_clicked = true;
                                         act_on_double_click(target);
                                       } else {
                                         [target
                                             performWindowDragWithEvent:event];
                                       }
                                       return nil;
                                     case HeaderSpot::App:
                                       forwarding = true;
                                       [app mouseMoved:event];
                                       if (left) {
                                         [app mouseDown:event];
                                       } else {
                                         [app rightMouseDown:event];
                                       }
                                       return nil;
                                     }
                                     return event;
                                   }];
}

/// A toolbar with nothing in it, which makes the title bar as tall as a
/// compact toolbar's, its buttons in the middle of it.
void give_header_toolbar(NSWindow *window) {
  NSToolbar *toolbar =
      [[NSToolbar alloc] initWithIdentifier:@"megatoy.header"];
  [window setToolbar:toolbar];
  [window setToolbarStyle:NSWindowToolbarStyleUnifiedCompact];
}

/**
 * Full screen has no header to hold the room of: the empty toolbar would
 * stand there as a blank band. It goes as the window starts to fill the
 * screen and comes back as it starts to leave.
 */
void watch_full_screen(NSWindow *window) {
  static bool watching = false;
  if (watching) {
    return;
  }
  watching = true;
  __weak NSWindow *watched = window;
  NSNotificationCenter *center = [NSNotificationCenter defaultCenter];
  [center addObserverForName:NSWindowWillEnterFullScreenNotification
                      object:window
                       queue:nil
                  usingBlock:^(NSNotification *) {
                    if (custom_header) {
                      [watched setToolbar:nil];
                    }
                  }];
  [center addObserverForName:NSWindowWillExitFullScreenNotification
                      object:window
                       queue:nil
                  usingBlock:^(NSNotification *) {
                    if (custom_header && watched != nil) {
                      give_header_toolbar(watched);
                    }
                  }];
}

} // namespace

bool can_take_header() { return true; }

void apply(SDL_Window *window, bool custom) {
  NSWindow *target = ns_window(window);
  if (target == nil) {
    return;
  }
  custom_header = custom;
  @autoreleasepool {
    if (custom) {
      [target setStyleMask:[target styleMask] |
                           NSWindowStyleMaskFullSizeContentView];
      [target setTitlebarAppearsTransparent:YES];
      [target setTitleVisibility:NSWindowTitleHidden];
      if (([target styleMask] & NSWindowStyleMaskFullScreen) == 0) {
        give_header_toolbar(target);
      }
      [target setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleNone];
      // The system would move the window from anywhere along the title bar,
      // the tabs too; it moves only from the header's empty parts, which
      // watch_header_presses moves it from.
      [target setMovable:NO];
      watch_header_presses(target);
      watch_full_screen(target);
    } else {
      [target setMovable:YES];
      [target setToolbar:nil];
      [target setToolbarStyle:NSWindowToolbarStyleAutomatic];
      [target setTitlebarSeparatorStyle:NSTitlebarSeparatorStyleAutomatic];
      [target setTitleVisibility:NSWindowTitleVisible];
      [target setTitlebarAppearsTransparent:NO];
      [target setStyleMask:[target styleMask] &
                           ~NSWindowStyleMaskFullSizeContentView];
    }
  }
}

bool is_fullscreen(SDL_Window *window) {
  NSWindow *target = ns_window(window);
  return target != nil &&
         ([target styleMask] & NSWindowStyleMaskFullScreen) != 0;
}

float system_buttons_width(SDL_Window *window) {
  NSWindow *target = ns_window(window);
  NSButton *zoom = [target standardWindowButton:NSWindowZoomButton];
  if (zoom == nil || [zoom isHidden]) {
    return 0.0f;
  }
  const NSRect frame = [zoom convertRect:[zoom bounds] toView:nil];
  // As far past the last button as the first stands in from the edge.
  NSButton *close = [target standardWindowButton:NSWindowCloseButton];
  const CGFloat margin =
      close != nil ? [close convertRect:[close bounds] toView:nil].origin.x
                   : 8.0;
  return static_cast<float>(NSMaxX(frame) + margin);
}

bool draws_captions() { return false; }
bool captions_take_imgui_input() { return false; }
Caption hovered_caption() { return Caption::None; }
Caption pressed_caption() { return Caption::None; }
float caption_width(SDL_Window *) { return 0.0f; }
void draw_caption_glyph(ImDrawList *, Caption, bool, const ImRect &, ImU32) {}

void close(SDL_Window *) {}

void process_event(SDL_Window *window, const SDL_Event &event) {
  // SDL gives the window back its own style as it leaves full screen, the
  // title bar above the content again and the frame as tall as it was less
  // the title bar; the header takes the style back and the window its
  // frame from before, kept with either header.
  static NSRect windowed_frame = NSZeroRect;
  if (event.type < SDL_EVENT_WINDOW_FIRST ||
      event.type > SDL_EVENT_WINDOW_LAST) {
    return;
  }
  NSWindow *target = ns_window(window);
  if (target == nil ||
      ([target styleMask] & NSWindowStyleMaskFullScreen) != 0) {
    return;
  }
  if (custom_header &&
      (([target styleMask] & NSWindowStyleMaskFullSizeContentView) == 0 ||
       [target toolbar] == nil ||
       [target titleVisibility] != NSWindowTitleHidden)) {
    apply(window, true);
    if (!NSIsEmptyRect(windowed_frame)) {
      [target setFrame:windowed_frame display:YES];
    }
    return;
  }
  windowed_frame = [target frame];
}

} // namespace ui::window_chrome::platform
