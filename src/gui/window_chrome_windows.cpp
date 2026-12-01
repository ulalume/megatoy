#include "gui/window_chrome_platform.hpp"

#include <SDL3/SDL.h>
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>

#include <cfloat>
#include <cmath>
#include <string>

namespace ui::window_chrome::platform {

namespace {

struct State {
  SDL_Window *window = nullptr;
  HWND hwnd = nullptr;
  bool custom = false;
  bool subclassed = false;
  Caption hovered = Caption::None;
  Caption pressed = Caption::None;
  Uint32 wake_event = 0;
  ImFont *glyphs = nullptr;
};

State &state() {
  static State value;
  return value;
}

UINT window_dpi(HWND hwnd) {
  using GetDpiForWindowFn = UINT(WINAPI *)(HWND);
  static const auto get_dpi =
      reinterpret_cast<GetDpiForWindowFn>(reinterpret_cast<void *>(
          GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow")));
  const UINT dpi = get_dpi != nullptr ? get_dpi(hwnd) : 0;
  return dpi != 0 ? dpi : 96;
}

int metric(int index, HWND hwnd) {
  using GetSystemMetricsForDpiFn = int(WINAPI *)(int, UINT);
  static const auto for_dpi =
      reinterpret_cast<GetSystemMetricsForDpiFn>(reinterpret_cast<void *>(
          GetProcAddress(GetModuleHandleW(L"user32.dll"),
                         "GetSystemMetricsForDpi")));
  return for_dpi != nullptr ? for_dpi(index, window_dpi(hwnd))
                            : GetSystemMetrics(index);
}

/// The resize border's thickness, which a maximized window also pushes
/// past the screen's edge.
int frame_height(HWND hwnd) {
  return metric(SM_CYFRAME, hwnd) + metric(SM_CXPADDEDBORDER, hwnd);
}
int frame_width(HWND hwnd) {
  return metric(SM_CXFRAME, hwnd) + metric(SM_CXPADDEDBORDER, hwnd);
}

/// Whether the window has its frame, not filling the screen.
bool framed(HWND hwnd) {
  return (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
}

/// A point in the client area, in the window's coordinates as ImGui has
/// them.
ImVec2 to_window(HWND hwnd, POINT client) {
  RECT rect{};
  GetClientRect(hwnd, &rect);
  int width = 0;
  int height = 0;
  SDL_GetWindowSize(state().window, &width, &height);
  const float scale =
      rect.right > 0 ? static_cast<float>(width) / static_cast<float>(rect.right)
                     : 1.0f;
  return ImVec2(static_cast<float>(client.x) * scale,
                static_cast<float>(client.y) * scale);
}

Caption caption_of(WPARAM hit) {
  switch (hit) {
  case HTMINBUTTON:
    return Caption::Minimize;
  case HTMAXBUTTON:
    return Caption::Maximize;
  case HTCLOSE:
    return Caption::Close;
  default:
    return Caption::None;
  }
}

/// The app draws the buttons, so a change the system reports outside the
/// client area has to bring a frame of its own.
void wake() {
  if (state().wake_event == 0) {
    return;
  }
  SDL_Event event{};
  event.type = state().wake_event;
  SDL_PushEvent(&event);
}

void set_hovered(Caption caption) {
  if (state().hovered != caption) {
    state().hovered = caption;
    wake();
  }
}

void set_pressed(Caption caption) {
  if (state().pressed != caption) {
    state().pressed = caption;
    wake();
  }
}

void act(Caption caption) {
  SDL_Window *window = state().window;
  switch (caption) {
  case Caption::Minimize:
    minimize(window);
    break;
  case Caption::Maximize:
    toggle_maximized(window);
    break;
  case Caption::Close:
    close(window);
    break;
  case Caption::None:
    break;
  }
}

LRESULT hit_test(HWND hwnd, LPARAM lparam, LRESULT hit) {
  if (hit != HTCLIENT) {
    return hit;
  }
  POINT point{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
  ScreenToClient(hwnd, &point);
  // The top edge resizes the window, as the frame's other edges do.
  if (!IsZoomed(hwnd) && point.y < frame_height(hwnd)) {
    RECT rect{};
    GetClientRect(hwnd, &rect);
    if (point.x < frame_width(hwnd)) {
      return HTTOPLEFT;
    }
    if (point.x >= rect.right - frame_width(hwnd)) {
      return HTTOPRIGHT;
    }
    return HTTOP;
  }
  const ImVec2 at = to_window(hwnd, point);
  const Regions &header = regions();
  if (at.y >= header.header_bottom) {
    return HTCLIENT;
  }
  if (header.minimize.Contains(at)) {
    return HTMINBUTTON;
  }
  if (header.maximize.Contains(at)) {
    return HTMAXBUTTON;
  }
  if (header.close.Contains(at)) {
    return HTCLOSE;
  }
  if (!header.popup_open) {
    for (const ImRect &rect : header.drag) {
      if (rect.Contains(at)) {
        return HTCAPTION;
      }
    }
  }
  return HTCLIENT;
}

LRESULT CALLBACK header_proc(HWND hwnd, UINT message, WPARAM wparam,
                             LPARAM lparam, UINT_PTR, DWORD_PTR) {
  if (!state().custom || !framed(hwnd)) {
    if (message == WM_NCDESTROY) {
      RemoveWindowSubclass(hwnd, header_proc, 1);
    }
    return DefSubclassProc(hwnd, message, wparam, lparam);
  }
  switch (message) {
  case WM_NCCALCSIZE:
    // The frame keeps its sides and bottom; the title bar goes, and the
    // client area runs to the window's top.
    if (wparam == TRUE) {
      auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(lparam);
      const LONG top = params->rgrc[0].top;
      const LRESULT result = DefSubclassProc(hwnd, message, wparam, lparam);
      if (result != 0) {
        return result;
      }
      params->rgrc[0].top = top + (IsZoomed(hwnd) ? frame_height(hwnd) : 0);
      return 0;
    }
    break;
  case WM_NCHITTEST:
    return hit_test(hwnd, lparam,
                    DefSubclassProc(hwnd, message, wparam, lparam));
  case WM_NCMOUSEMOVE: {
    set_hovered(caption_of(wparam));
    TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
    TrackMouseEvent(&track);
    if (caption_of(wparam) != Caption::None) {
      return 0;
    }
    break;
  }
  case WM_NCMOUSELEAVE:
    set_hovered(Caption::None);
    set_pressed(Caption::None);
    break;
  case WM_MOUSEMOVE:
    set_hovered(Caption::None);
    break;
  case WM_NCLBUTTONDOWN:
  case WM_NCLBUTTONDBLCLK:
    // The buttons are the app's to draw: the system is kept from drawing
    // its own over them.
    if (const Caption caption = caption_of(wparam); caption != Caption::None) {
      set_pressed(caption);
      return 0;
    }
    break;
  case WM_NCLBUTTONUP:
    if (const Caption caption = caption_of(wparam); caption != Caption::None) {
      const Caption was = state().pressed;
      set_pressed(Caption::None);
      if (caption == was) {
        act(caption);
      }
      return 0;
    }
    break;
  case WM_NCRBUTTONDOWN:
  case WM_NCRBUTTONUP:
    if (caption_of(wparam) != Caption::None) {
      return 0;
    }
    break;
  case WM_NCDESTROY:
    RemoveWindowSubclass(hwnd, header_proc, 1);
    break;
  default:
    break;
  }
  return DefSubclassProc(hwnd, message, wparam, lparam);
}

/// The font the system draws its title bar's buttons in: Segoe Fluent
/// Icons, or Segoe MDL2 Assets before it.
void load_glyphs() {
  static bool tried = false;
  if (tried || ImGui::GetCurrentContext() == nullptr) {
    return;
  }
  tried = true;
  wchar_t fonts[MAX_PATH];
  const UINT length = GetWindowsDirectoryW(fonts, MAX_PATH);
  if (length == 0 || length >= MAX_PATH) {
    return;
  }
  for (const wchar_t *name : {L"\\Fonts\\SegoeIcons.ttf",
                              L"\\Fonts\\segmdl2.ttf"}) {
    std::wstring path = std::wstring(fonts) + name;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
      continue;
    }
    char utf8[MAX_PATH * 3];
    if (WideCharToMultiByte(CP_UTF8, 0, path.c_str(), -1, utf8, sizeof(utf8),
                            nullptr, nullptr) == 0) {
      continue;
    }
    state().glyphs = ImGui::GetIO().Fonts->AddFontFromFileTTF(utf8, 10.0f);
    if (state().glyphs != nullptr) {
      return;
    }
  }
}

} // namespace

bool can_take_header() { return true; }

void apply(SDL_Window *window, bool custom) {
  State &chrome = state();
  chrome.window = window;
  chrome.hwnd = static_cast<HWND>(SDL_GetPointerProperty(
      SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER,
      nullptr));
  if (chrome.hwnd == nullptr) {
    return;
  }
  chrome.custom = custom;
  if (!chrome.subclassed) {
    chrome.subclassed =
        SetWindowSubclass(chrome.hwnd, header_proc, 1, 0) != FALSE;
    chrome.wake_event = SDL_RegisterEvents(1);
    load_glyphs();
  }
  chrome.hovered = Caption::None;
  chrome.pressed = Caption::None;
  SetWindowPos(chrome.hwnd, nullptr, 0, 0, 0, 0,
               SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                   SWP_NOOWNERZORDER | SWP_NOACTIVATE);
}

bool is_fullscreen(SDL_Window *window) {
  return (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
}

float system_buttons_width(SDL_Window *) { return 0.0f; }

bool draws_captions() { return true; }
bool captions_take_imgui_input() { return false; }
Caption hovered_caption() { return state().hovered; }
Caption pressed_caption() { return state().pressed; }

float caption_width(SDL_Window *) {
  const HWND hwnd = state().hwnd;
  if (hwnd == nullptr) {
    return 46.0f;
  }
  // As wide as the system's own, 46 pixels at 96 dots per inch.
  const POINT width{46 * static_cast<LONG>(window_dpi(hwnd)) / 96, 0};
  return std::round(to_window(hwnd, width).x);
}

void draw_caption_glyph(ImDrawList *draw_list, Caption caption,
                        bool maximized, const ImRect &rect, ImU32 color) {
  ImFont *font = state().glyphs;
  if (font == nullptr) {
    draw_drawn_caption_glyph(draw_list, caption, maximized, rect, color);
    return;
  }
  const char *glyph = nullptr;
  switch (caption) {
  case Caption::Minimize:
    glyph = "\xee\xa4\xa1"; // U+E921 ChromeMinimize
    break;
  case Caption::Maximize:
    glyph = maximized ? "\xee\xa4\xa3"  // U+E923 ChromeRestore
                      : "\xee\xa4\xa2"; // U+E922 ChromeMaximize
    break;
  case Caption::Close:
    glyph = "\xee\xa2\xbb"; // U+E8BB ChromeClose
    break;
  case Caption::None:
    return;
  }
  const float size = std::round(
      10.0f * static_cast<float>(window_dpi(state().hwnd)) / 96.0f);
  const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, glyph);
  const ImVec2 at(std::round(rect.GetCenter().x - extent.x * 0.5f),
                  std::round(rect.GetCenter().y - extent.y * 0.5f));
  draw_list->AddText(font, size, at, color, glyph);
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

void close(SDL_Window *) {
  if (const HWND hwnd = state().hwnd) {
    PostMessageW(hwnd, WM_CLOSE, 0, 0);
  }
}

void process_event(SDL_Window *, const SDL_Event &) {}

} // namespace ui::window_chrome::platform
