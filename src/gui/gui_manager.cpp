#include "gui_manager.hpp"
#include "core/utf8_utils.hpp"
#include "fonts/icon_font.hpp"
#include "fonts/system_font.hpp"
#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/input/key_positions.hpp"
#include "gui/input/touch.hpp"
#include "gui/layouts.hpp"
#include "gui/native_menu.hpp"
#include "gui/os_file_drop.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/styles/theme.hpp"
#include "gui/tab_bar_lines.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#include "patches/instrument_icons.hpp"
#include "platform/file_dialog.hpp"
#include "platform/host.hpp"
#include <algorithm>
#include <filesystem>
#include <imgui.h>
#if defined(__EMSCRIPTEN__)
#include "gui/web_layout_storage.hpp"
#include "platform/web/clipboard.hpp"
#include <emscripten.h>
#include <emscripten/html5.h>
#endif
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>
#include <iostream>
#include <string>
#include <utility>

#include <SDL3/SDL_opengl.h>

GuiManager::~GuiManager() { shutdown(); }

bool GuiManager::initialize(const char *title, int width, int height) {
  const auto fail = [this](const char *what) {
    std::cerr << "Failed to " << what << ": " << SDL_GetError() << std::endl;
    close_window();
    return false;
  };

  // The fingers drive the mouse instead: see ui::touch::drag_to_scroll().
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#if defined(__EMSCRIPTEN__)
  // A lift the browser loses is made good when it says none is left.
  const auto all_lifted = [](int, const EmscriptenTouchEvent *event, void *) {
    for (int i = 0; i < event->numTouches; ++i) {
      if (!event->touches[i].isChanged) {
        return false;
      }
    }
    ui::touch::release_all();
    return false;
  };
  emscripten_set_touchend_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr,
                                   true, all_lifted);
  emscripten_set_touchcancel_callback(EMSCRIPTEN_EVENT_TARGET_WINDOW, nullptr,
                                      true, all_lifted);
#endif
  if (!SDL_Init(SDL_INIT_VIDEO)) {
    return fail("initialize SDL3");
  }
  ui::native_menu::release_close_window_shortcut();

  int context_flags = 0;
  int profile = SDL_GL_CONTEXT_PROFILE_CORE;
#if defined(__EMSCRIPTEN__)
  profile = SDL_GL_CONTEXT_PROFILE_ES;
  constexpr int kGlVersion[] = {3, 0};
  constexpr const char *kGlslVersion = "#version 300 es";
#elif defined(__APPLE__)
  context_flags = SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG;
  constexpr int kGlVersion[] = {3, 2};
  constexpr const char *kGlslVersion = "#version 150";
#else
  constexpr int kGlVersion[] = {3, 0};
  constexpr const char *kGlslVersion = "#version 130";
#endif
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, context_flags);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, profile);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, kGlVersion[0]);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, kGlVersion[1]);
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  // ImGui draws without either buffer, and each is the size of the window.
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);

  window_ = SDL_CreateWindow(title, width, height,
                             SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE |
                                 SDL_WINDOW_HIGH_PIXEL_DENSITY);
  if (window_ == nullptr) {
    return fail("create SDL3 window");
  }
  SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED,
                        SDL_WINDOWPOS_CENTERED);

  gl_context_ = SDL_GL_CreateContext(window_);
  if (gl_context_ == nullptr) {
    return fail("create OpenGL context");
  }
  if (!SDL_GL_MakeCurrent(window_, gl_context_)) {
    return fail("make OpenGL context current");
  }
  if (!SDL_GL_SetSwapInterval(1)) {
    std::cerr << "Warning: unable to enable VSync: " << SDL_GetError()
              << std::endl;
  }

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard |
                    ImGuiConfigFlags_NavEnableGamepad |
                    ImGuiConfigFlags_DockingEnable;
#if defined(__EMSCRIPTEN__)
  // On a phone a finger on a window's empty space means to scroll it.
  io.ConfigWindowsMoveFromTitleBarOnly = true;
#endif

  theme_ = preferences_.theme();
  apply_ui_scale(preferences_.ui_preferences().ui_scale);

  ImGui_ImplSDL3_InitForOpenGL(window_, gl_context_);
#if defined(__EMSCRIPTEN__)
  platform::web::follow_paste(window_);
  ImGui::GetPlatformIO().Platform_SetClipboardTextFn = [](ImGuiContext *,
                                                          const char *text) {
    platform::web::set_clipboard_text(text);
  };
#endif
  if (!platform::host::has_keyboard_layout()) {
    ui::typed_characters().start_from_a_guess();
  }
  ImGui_ImplOpenGL3_Init(kGlslVersion);

#if !defined(__EMSCRIPTEN__)
  platform::file_dialog::initialize();
#endif

  ui::init_icon_font();
  ui::init_system_font();
  ui::window_chrome::attach(
      window_, preferences_.ui_preferences().use_system_title_bar);

  load_layout();
  return true;
}

void GuiManager::shutdown() {
  if (window_ == nullptr) {
    return;
  }
#if !defined(__EMSCRIPTEN__)
  platform::file_dialog::shutdown();
#endif
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();
  close_window();
}

void GuiManager::close_window() {
  if (gl_context_ != nullptr) {
    SDL_GL_DestroyContext(std::exchange(gl_context_, nullptr));
  }
  if (window_ != nullptr) {
    SDL_DestroyWindow(std::exchange(window_, nullptr));
  }
  SDL_Quit();
}

bool GuiManager::take_close_request() {
  return std::exchange(close_requested_, false) || window_ == nullptr;
}

namespace {

#if defined(__EMSCRIPTEN__)
// clang-format off
EM_JS(int, browser_on_apple_system, (), {
  const platform = navigator.userAgentData?.platform || navigator.platform || "";
  return /Mac|iPhone|iPad|iOS/i.test(platform) ? 1 : 0;
});
// clang-format on
#endif

/// Whether the system tells no key's release while Command is held.
bool command_hides_key_releases() {
#if defined(__APPLE__)
  return true;
#elif defined(__EMSCRIPTEN__)
  static const bool apple = browser_on_apple_system() != 0;
  return apple;
#else
  return false;
#endif
}

/// How wide the widest instrument icon is drawn at the text's size, worked
/// out again when that size changes.
float widest_instrument_icon() {
  static float font_size = 0.0f;
  static float widest = 0.0f;
  if (ImGui::GetFontSize() != font_size) {
    font_size = ImGui::GetFontSize();
    widest = ImGui::CalcTextSize(patches::instrument_icons::none_glyph()).x;
    for (const auto &group : patches::instrument_icons::groups()) {
      for (const auto &icon : group.icons) {
        widest = std::max(widest, ImGui::CalcTextSize(icon.glyph).x);
      }
    }
  }
  return widest;
}

/// A tab's width showing its icon, the first letter of its name and the
/// ellipsis after: ImGui keeps a letter that fits with a pixel to spare.
float shrunk_tab_width() {
  const ImFont *font = ImGui::GetFont();
  return ui::window_tab_padding().x * 2.0f + widest_instrument_icon() +
         ImGui::CalcTextSize(" M").x +
         ImGui::GetFontBaked()->GetCharAdvance(font->EllipsisChar) + 1.0f;
}

} // namespace

void GuiManager::begin_frame(bool waveform_shown) {
  if (window_ == nullptr) {
    return;
  }

  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  begin_layout(waveform_shown);
}

void GuiManager::begin_layout(bool waveform_shown) {
  ui::touch::before_new_frame();
  ImGui::NewFrame();
  // A finger lands without hovering first, so a tap meant to select a tab
  // would find its close button already there: under a finger only the
  // selected tab shows one.
  ImGui::GetStyle().TabCloseButtonMinWidthUnselected =
      ImGui::GetIO().MouseSource == ImGuiMouseSource_TouchScreen ? FLT_MAX
                                                                 : 0.0f;
  // Tabs too many for their bar narrow down to their icon and a letter of
  // their name before the bar scrolls.
  ImGui::GetStyle().TabMinWidthShrink = shrunk_tab_width();
  ui::touch::drag_to_scroll();
  ui::layouts::fit_footer_to_width();
  ui::layouts::fit_footer_to_waveform(waveform_shown);
  ui::layouts::fit_sidebar_to_width();
  ui::areas::close_empty_main_group();

  ui::window_chrome::begin_frame();

  ImGuiViewport *viewport = ImGui::GetMainViewport();
  ImGuiID dockspace_id = viewport->ID;

  ui::push_window_tab_padding();
  // ImGui draws the room between the areas at rest in the border colour.
  ImGui::PushStyleColor(
      ImGuiCol_Border, ui::styles::color(ui::styles::MegatoyCol::AreaSplitter));
  ui::dock_space_over_viewport(dockspace_id, viewport);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();

  // An arrangement saved before the areas were fixed may have views where
  // they no longer go; it is laid out afresh.
  if (layout_ == Layout::Loaded) {
    layout_ = ui::areas::layout_fits_areas() ? Layout::Shown : Layout::Default;
  }
  if (layout_ == Layout::Default) {
    layout_ = Layout::Shown;
    build_default_layout(dockspace_id);
  }
  ui::areas::refuse_outer_docking(dockspace_id);
}

void GuiManager::build_default_layout(unsigned int dockspace_id) {
  focus_editor_ = true;
  ImGui::DockBuilderRemoveNode(dockspace_id);
  ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspace_id, ImGui::GetMainViewport()->Size);
  ui::layouts::build_default_layout(dockspace_id);
  ImGui::DockBuilderFinish(dockspace_id);
  // Saved like a change made by hand, so a reset outlasts a reload.
  ImGui::MarkIniSettingsDirty();
}

void GuiManager::end_layout() {
  if (std::exchange(focus_editor_, false)) {
    ImGui::SetWindowFocus(
        ui::patch_editor_window_title(ui::PATCH_EDITOR_TITLE, 1).c_str());
  }
#if defined(__EMSCRIPTEN__)
  ui::save_web_layout();
#endif
  ui::finish_tab_bars();
  ImGui::Render();
}

void GuiManager::end_frame() {
  if (window_ == nullptr) {
    return;
  }

  end_layout();
  int display_w = 0;
  int display_h = 0;
  SDL_GetWindowSizeInPixels(window_, &display_w, &display_h);
  glViewport(0, 0, display_w, display_h);
  glClearColor(0.45f, 0.55f, 0.60f, 1.00f);
  glClear(GL_COLOR_BUFFER_BIT);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

  if (!SDL_GL_SwapWindow(window_)) {
    std::cerr << "Failed to swap buffers: " << SDL_GetError() << std::endl;
  }
}

bool GuiManager::is_minimized() const {
  return window_ != nullptr &&
         (SDL_GetWindowFlags(window_) & SDL_WINDOW_MINIMIZED) != 0;
}

bool GuiManager::is_window(SDL_WindowID id) const {
  return id == SDL_GetWindowID(window_);
}

void GuiManager::process_event(const SDL_Event &event) {
  ImGui_ImplSDL3_ProcessEvent(&event);
  ui::window_chrome::process_event(event);

  switch (event.type) {
  case SDL_EVENT_KEY_DOWN:
    // Not while text is typed, where a key may go to an input method
    // instead of typing its character.
    if (!ImGui::GetIO().WantTextInput) {
      ui::typed_characters().learn(event.key);
    }
    break;
  case SDL_EVENT_KEYMAP_CHANGED:
    ui::typed_characters().forget();
    break;
  case SDL_EVENT_KEY_UP:
    // Apple's systems, and the browsers there, tell no key's release while
    // Command is held, so a key let go before it would stay held: each is
    // let go with Command. Also one whose press is still queued; ImGui drops
    // the release of a key already up.
    if (command_hides_key_releases() &&
        (event.key.scancode == SDL_SCANCODE_LGUI ||
         event.key.scancode == SDL_SCANCODE_RGUI)) {
      ImGuiIO &io = ImGui::GetIO();
      for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart;
           ++key) {
        const auto named = static_cast<ImGuiKey>(key);
        if (named < ImGuiKey_LeftCtrl || named > ImGuiKey_RightSuper) {
          io.AddKeyEvent(named, false);
        }
      }
    }
    break;
  case SDL_EVENT_QUIT:
    close_requested_ = true;
    break;
  case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    if (is_window(event.window.windowID)) {
      close_requested_ = true;
    }
    break;
  case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
    if (is_window(event.window.windowID)) {
      windowed_.reset();
    }
    break;
  case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    if (is_window(event.window.windowID) &&
        ui_scale_preference_ == ui::scale::kAuto) {
      apply_ui_scale(ui_scale_preference_);
    }
    break;
  // Only a screen touched directly: a trackpad's fingers are the pointer's.
  case SDL_EVENT_FINGER_DOWN:
  case SDL_EVENT_FINGER_MOTION:
  case SDL_EVENT_FINGER_UP:
  case SDL_EVENT_FINGER_CANCELED:
    if (SDL_GetTouchDeviceType(event.tfinger.touchID) ==
        SDL_TOUCH_DEVICE_DIRECT) {
      const ImVec2 size = ImGui::GetIO().DisplaySize;
      const ImVec2 pos(event.tfinger.x * size.x, event.tfinger.y * size.y);
      const auto id = static_cast<std::uint64_t>(event.tfinger.fingerID);
      if (event.type == SDL_EVENT_FINGER_DOWN) {
        ui::touch::finger_down(id, pos);
      } else if (event.type == SDL_EVENT_FINGER_MOTION) {
        ui::touch::finger_moved(id, pos);
      } else {
        ui::touch::finger_up(id);
      }
    }
    break;
  // Files dragged in from outside: the pointer follows them, for the place
  // under it to answer, and they go to the place they are let go over.
  case SDL_EVENT_DROP_BEGIN:
    ui::os_file_drop::begin();
    break;
  case SDL_EVENT_DROP_POSITION:
    if (is_window(event.drop.windowID)) {
      ImGui::GetIO().AddMousePosEvent(event.drop.x, event.drop.y);
      ui::os_file_drop::moved();
    }
    break;
  case SDL_EVENT_DROP_FILE:
    if (event.drop.data != nullptr) {
      ui::os_file_drop::add(megatoy::utf8::to_path(event.drop.data));
    }
    break;
  case SDL_EVENT_DROP_COMPLETE:
    ui::os_file_drop::complete();
    break;
  default:
    break;
  }
}

bool GuiManager::poll_events(int timeout_ms) {
  if (window_ == nullptr) {
    return false;
  }

  for (const auto &key : platform::host::take_keyboard_layout()) {
    ui::typed_characters().learn(ui::place_named(key.place),
                                 static_cast<SDL_Keycode>(key.typed));
  }

  SDL_Event event;
  bool received_event = false;
  if (timeout_ms > 0 && SDL_WaitEventTimeout(&event, timeout_ms)) {
    process_event(event);
    received_event = true;
  }
  while (SDL_PollEvent(&event)) {
    process_event(event);
    received_event = true;
  }
  return received_event;
}

void GuiManager::reset_layout() { layout_ = Layout::Default; }

void GuiManager::set_window_title(const std::string &title) {
  if (window_ == nullptr || title == window_title_) {
    return;
  }
  window_title_ = title;
  SDL_SetWindowTitle(window_, title.c_str());
}

bool GuiManager::is_fullscreen() const {
  return (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
}

void GuiManager::set_fullscreen(bool enable) {
  if (window_ == nullptr || enable == is_fullscreen()) {
    return;
  }
  if (enable) {
    auto &windowed = windowed_.emplace();
    SDL_GetWindowPosition(window_, &windowed.x, &windowed.y);
    SDL_GetWindowSize(window_, &windowed.w, &windowed.h);
    SDL_SetWindowFullscreenMode(window_, nullptr);
  }
  if (!SDL_SetWindowFullscreen(window_, enable)) {
    std::cerr << "Failed to " << (enable ? "enable" : "exit")
              << " fullscreen: " << SDL_GetError() << std::endl;
    return;
  }
  if (!enable && windowed_) {
    SDL_SetWindowPosition(window_, windowed_->x, windowed_->y);
    SDL_SetWindowSize(window_, windowed_->w, windowed_->h);
  }
}

void GuiManager::set_theme(ui::styles::ThemeId theme) {
  theme_ = theme;
  ui::styles::apply_style(theme_, ui_scale_);
}

float GuiManager::display_scale() const {
  if (window_ == nullptr) {
    return 1.0f;
  }
  const float scale =
      SDL_GetDisplayContentScale(SDL_GetDisplayForWindow(window_));
  return scale > 0.0f ? scale : 1.0f;
}

void GuiManager::apply_ui_scale(float preference) {
  ui_scale_preference_ = preference;
  ui_scale_ = ui::scale::resolve(preference, display_scale());
  ui::styles::apply_style(theme_, ui_scale_);
}

void GuiManager::load_layout() {
  ImGuiIO &io = ImGui::GetIO();
#if defined(__EMSCRIPTEN__)
  // Kept in the page's storage instead: ImGui only says when it changed, and
  // save_web_layout() writes it.
  io.IniFilename = nullptr;
  io.IniSavingRate = 1.0f;
  const bool saved = ui::load_web_layout();
#else
  ini_path_ = preferences_.get_imgui_ini_file().generic_string();
  io.IniFilename = ini_path_.c_str();
  const bool saved = std::filesystem::exists(ini_path_);
#endif
  layout_ = saved ? Layout::Loaded : Layout::Default;
}
