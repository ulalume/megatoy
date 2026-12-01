#include "gui_manager.hpp"
#include "core/utf8_utils.hpp"
#include "fonts/icon_font.hpp"
#include "gui/app_window.hpp"
#include "gui/areas.hpp"
#include "gui/imgui_ini_bridge.hpp"
#include "gui/input/key_positions.hpp"
#include "gui/input/touch.hpp"
#include "gui/layouts.hpp"
#include "gui/os_file_drop.hpp"
#if defined(__APPLE__)
#include "gui/mac_window_menu.hpp"
#endif
#include "gui/styles/megatoy_style.hpp"
#include "gui/styles/theme.hpp"
#include "gui/tab_bar_lines.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_chrome.hpp"
#include "gui/window_title.hpp"
#include "patches/instrument_icons.hpp"
#include "platform/file_dialog.hpp"
#include "platform/host.hpp"
#include "platform/platform_config.hpp"
#include <algorithm>
#include <filesystem>
#include <imgui.h>
#if defined(MEGATOY_PLATFORM_WEB)
#define IMGUI_IMPL_OPENGL_ES3 1
#include <emscripten.h>
#include <emscripten/html5.h>
#endif
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>
#include <iostream>
#include <string>

#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <GLES2/gl2.h>
#else
#include <SDL3/SDL_opengl.h>
#endif

#if defined(_MSC_VER) && (_MSC_VER >= 1900) &&                                 \
    !defined(IMGUI_DISABLE_WIN32_FUNCTIONS)
#pragma comment(lib, "legacy_stdio_definitions")
#endif

GuiManager::GuiManager(PreferenceManager &preferences)
    : preferences_(preferences), window_(nullptr), gl_context_(nullptr),
      initialized_(false), should_close_(false), window_id_(0),
      fullscreen_(false), windowed_pos_x_(0), windowed_pos_y_(0),
      windowed_width_(0), windowed_height_(0), first_frame_(true),
      first_end_frame_(false), pending_imgui_ini_update_(false),
      imgui_ini_file_path_(), theme_(ui::styles::ThemeId::Megatoy) {}

GuiManager::~GuiManager() { shutdown(); }

bool GuiManager::initialize(const std::string &window_title, int width,
                            int height) {
  if (initialized_) {
    return true;
  }

  // The fingers drive the mouse instead: see ui::touch::drag_to_scroll().
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
#if defined(MEGATOY_PLATFORM_WEB)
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
    std::cerr << "Failed to initialize SDL3: " << SDL_GetError() << std::endl;
    return false;
  }
#if defined(__APPLE__)
  megatoy::gui::release_close_window_shortcut();
#endif

  // Decide GL+GLSL versions
#if defined(IMGUI_IMPL_OPENGL_ES2)
  // GL ES 2.0 + GLSL 100
  const char *glsl_version = "#version 100";
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(MEGATOY_PLATFORM_WEB)
  const char *glsl_version = "#version 300 es";
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#elif defined(__APPLE__)
  // GL 3.2 + GLSL 150
  const char *glsl_version = "#version 150";
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS,
                      SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
#else
  // GL 3.0 + GLSL 130
  const char *glsl_version = "#version 130";
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
  SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#endif
  SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
  SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
  SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

  Uint64 window_flags =
      SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;

  window_ = SDL_CreateWindow(window_title.c_str(), width, height, window_flags);
  if (window_ == nullptr) {
    std::cerr << "Failed to create SDL3 window: " << SDL_GetError()
              << std::endl;
    SDL_Quit();
    return false;
  }
  SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED,
                        SDL_WINDOWPOS_CENTERED);

  gl_context_ = SDL_GL_CreateContext(window_);
  if (gl_context_ == nullptr) {
    std::cerr << "Failed to create OpenGL context: " << SDL_GetError()
              << std::endl;
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
    return false;
  }

  if (!SDL_GL_MakeCurrent(window_, gl_context_)) {
    std::cerr << "Failed to make OpenGL context current: " << SDL_GetError()
              << std::endl;
    SDL_GL_DestroyContext(gl_context_);
    gl_context_ = nullptr;
    SDL_DestroyWindow(window_);
    window_ = nullptr;
    SDL_Quit();
    return false;
  }

  if (!SDL_GL_SetSwapInterval(1)) {
    std::cerr << "Warning: unable to enable VSync: " << SDL_GetError()
              << std::endl;
  }

  SDL_GetWindowPosition(window_, &windowed_pos_x_, &windowed_pos_y_);
  SDL_GetWindowSize(window_, &windowed_width_, &windowed_height_);
  window_id_ = SDL_GetWindowID(window_);

  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGuiIO &io = ImGui::GetIO();
  (void)io;

  io.ConfigFlags |=
      ImGuiConfigFlags_NavEnableKeyboard; // Enable Keyboard Controls
  io.ConfigFlags |=
      ImGuiConfigFlags_NavEnableGamepad; // Enable Gamepad Controls

  io.ConfigFlags |= ImGuiConfigFlags_DockingEnable; // Enable Docking
#if defined(MEGATOY_PLATFORM_WEB)
  // On a phone a finger on a window's empty space means to scroll it.
  io.ConfigWindowsMoveFromTitleBarOnly = true;
#endif

  theme_ = preferences_.theme();
  apply_ui_scale(preferences_.ui_preferences().ui_scale);

  ImGui_ImplSDL3_InitForOpenGL(window_, gl_context_);
  if (!platform::host::has_keyboard_layout()) {
    ui::typed_characters().start_from_a_guess();
  }
  ImGui_ImplOpenGL3_Init(glsl_version);

  if (!platform::file_dialog::initialize()) {
    std::cerr << "Native File Dialog unavailable; directory picker disabled\n";
  }

  ui::init_icon_font();
  ui::window_chrome::attach(
      window_, preferences_.ui_preferences().use_system_title_bar);

  sync_imgui_ini();
  sync_web_imgui_ini();

  should_close_ = false;
  initialized_ = true;
  return true;
}

void GuiManager::shutdown() {
  if (!initialized_) {
    return;
  }

  platform::file_dialog::shutdown();
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplSDL3_Shutdown();
  ImGui::DestroyContext();

  if (gl_context_) {
    SDL_GL_DestroyContext(gl_context_);
    gl_context_ = nullptr;
  }

  if (window_) {
    SDL_DestroyWindow(window_);
    window_ = nullptr;
  }
  window_id_ = 0;
  SDL_Quit();

  fullscreen_ = false;
  should_close_ = false;
  initialized_ = false;
}

bool GuiManager::get_should_close() const { return !window_ || should_close_; }

void GuiManager::set_should_close(bool value) { should_close_ = value; }

namespace {

#if defined(MEGATOY_PLATFORM_WEB)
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
#elif defined(MEGATOY_PLATFORM_WEB)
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
  if (!initialized_) {
    return;
  }

  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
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
  if (check_loaded_layout_ && !(first_frame_ && !web_layout_loaded_)) {
    check_loaded_layout_ = false;
    if (!ui::areas::layout_fits_areas()) {
      first_frame_ = true;
      web_layout_loaded_ = false;
    }
  }
  if (first_frame_ && !web_layout_loaded_) {
    check_loaded_layout_ = false;
    setup_default_layout(dockspace_id);
  }
  ui::areas::refuse_outer_docking(dockspace_id);
}

void GuiManager::setup_default_layout(unsigned int dockspace_id) {
  first_frame_ = false;
  first_end_frame_ = true;

  ImGui::DockBuilderRemoveNode(dockspace_id);
  ImGui::DockBuilderAddNode(dockspace_id, ImGuiDockNodeFlags_DockSpace);
  ImGui::DockBuilderSetNodeSize(dockspace_id, ImGui::GetMainViewport()->Size);
  ui::layouts::build_default_layout(dockspace_id);
  ImGui::DockBuilderFinish(dockspace_id);
  // Saved like a change made by hand, so a reset outlasts a reload.
  ImGui::MarkIniSettingsDirty();
}

void GuiManager::end_frame() {
  if (first_end_frame_) {
    first_end_frame_ = false;
    auto patch_editor_title = std::string(ui::PATCH_EDITOR_TITLE) + "###" +
                              std::string(ui::PATCH_EDITOR_TITLE);
    ImGui::SetWindowFocus(patch_editor_title.c_str());
    std::cout << "First end frame" << std::endl;
  }
  if (!initialized_) {
    return;
  }

  if (web_ini_loaded_) {
    ui::save_web_layout_ini();
  }

  ui::finish_tab_bars();

  ImGui::Render();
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
    should_close_ = true;
    break;
  case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    if (event.window.windowID == window_id_) {
      should_close_ = true;
    }
    break;
  case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
    if (event.window.windowID == window_id_ &&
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
    if (event.drop.windowID == window_id_) {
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
  if (!initialized_) {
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

void GuiManager::sync_imgui_ini() {
  set_imgui_ini_file(preferences_.get_imgui_ini_file().generic_string());
}

void GuiManager::apply_theme() {
  set_theme(preferences_.theme());
  preferences_.set_theme(theme_);
}

void GuiManager::reset_layout() {
  first_frame_ = true;
  web_layout_loaded_ = false;
}

void GuiManager::set_window_title(const std::string &title) {
  if (!initialized_ || window_ == nullptr || title == window_title_) {
    return;
  }
  window_title_ = title;
  SDL_SetWindowTitle(window_, title.c_str());
}

void GuiManager::set_fullscreen(bool enable) {
  if (!initialized_ || window_ == nullptr) {
    return;
  }

  if (enable == fullscreen_) {
    return;
  }

  if (enable) {
    SDL_GetWindowPosition(window_, &windowed_pos_x_, &windowed_pos_y_);
    SDL_GetWindowSize(window_, &windowed_width_, &windowed_height_);
    SDL_SetWindowFullscreenMode(window_, nullptr);
    if (SDL_SetWindowFullscreen(window_, true)) {
      fullscreen_ = true;
    } else {
      std::cerr << "Failed to enable fullscreen: " << SDL_GetError()
                << std::endl;
    }
  } else {
    if (SDL_SetWindowFullscreen(window_, false)) {
      SDL_SetWindowPosition(window_, windowed_pos_x_, windowed_pos_y_);
      SDL_SetWindowSize(window_, windowed_width_ > 0 ? windowed_width_ : 800,
                        windowed_height_ > 0 ? windowed_height_ : 600);
      fullscreen_ = false;
    } else {
      std::cerr << "Failed to exit fullscreen: " << SDL_GetError() << std::endl;
    }
  }
}

void GuiManager::use_system_title_bar(bool system_title_bar) {
  ui::window_chrome::use_system_title_bar(system_title_bar);
}

bool GuiManager::supports_custom_header() const {
  return megatoy::platform::is_desktop();
}

bool GuiManager::supports_fullscreen() const {
  return megatoy::platform::is_desktop();
}

bool GuiManager::supports_quit() const {
  return megatoy::platform::is_desktop();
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

void GuiManager::set_imgui_ini_file(const std::string &path) {
  imgui_ini_file_path_ = path;
  if (imgui_ini_file_path_.empty()) {
    first_frame_ = true;
  } else {
    first_frame_ = !std::filesystem::exists(imgui_ini_file_path_);
  }
  pending_imgui_ini_update_ = true;
  apply_imgui_ini_binding();
}

void GuiManager::apply_imgui_ini_binding() {
  if (!pending_imgui_ini_update_) {
    return;
  }

  if (ImGui::GetCurrentContext() == nullptr) {
    return;
  }

  ImGuiIO &io = ImGui::GetIO();
  if (megatoy::platform::is_web()) {
    // Kept in the page's storage instead: ImGui only says when it changed,
    // and save_web_layout_ini() writes it.
    io.IniFilename = nullptr;
    io.IniSavingRate = 1.0f;
  } else {
    io.IniFilename =
        imgui_ini_file_path_.empty() ? nullptr : imgui_ini_file_path_.c_str();
  }
  pending_imgui_ini_update_ = false;
}


void GuiManager::sync_web_imgui_ini() {
  if (!megatoy::platform::is_web() || web_ini_loaded_ ||
      ImGui::GetCurrentContext() == nullptr) {
    return;
  }
  web_layout_loaded_ = ui::load_web_layout_ini();
  first_frame_ = !web_layout_loaded_;
  check_loaded_layout_ = true;
  web_ini_loaded_ = true;
}
