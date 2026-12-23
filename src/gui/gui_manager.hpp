#pragma once

#include "gui/styles/theme.hpp"
#include "gui/ui_scale.hpp"
#include "preferences/preference_manager.hpp"
#include <optional>
#include <string>

#include <SDL3/SDL.h>

/// The SDL3 window and its events, ImGui setup and rendering, the theme and
/// scale from the preferences, and the file dialog's lifetime.
class GuiManager {
public:
  explicit GuiManager(PreferenceManager &preferences)
      : preferences_(preferences) {}
  ~GuiManager();

  GuiManager(const GuiManager &) = delete;
  GuiManager &operator=(const GuiManager &) = delete;
  GuiManager(GuiManager &&) = delete;
  GuiManager &operator=(GuiManager &&) = delete;

  /// Opens the window and starts ImGui in it; false on failure.
  bool initialize(const char *title, int width, int height);

  void shutdown();

  /// Whether the system asked to close the window since the last call, or
  /// there is none.
  bool take_close_request();

  /// Begin a new frame and apply any requested layout reset; the footer is
  /// fitted to `waveform_shown`, the waveform's preference.
  void begin_frame(bool waveform_shown);

  void end_frame();

  /// What a new frame and its end do in ImGui alone, without the window.
  void begin_layout(bool waveform_shown);
  void end_layout();

  /// Wait up to `timeout_ms` for an event, then drain the SDL queue. Returns
  /// as soon as input arrives.
  bool poll_events(int timeout_ms = 0);

  bool is_minimized() const;

  /// Rebuilds the default arrangement from the next frame.
  void reset_layout();

  /// The title of the application's window; unchanged titles cost nothing.
  void set_window_title(const std::string &title);

  bool is_fullscreen() const;
  void set_fullscreen(bool enable);

  void set_theme(ui::styles::ThemeId theme);

  /// Rebuild the style for a scale preference; 0 follows the display.
  void apply_ui_scale(float preference);
  /// Enlargement the display asks content for; 1.0 when it cannot be read.
  float display_scale() const;

private:
  enum class Layout {
    /// Read from what was saved, still to be checked against the areas.
    Loaded,
    /// The default is to be built.
    Default,
    Shown,
  };

  PreferenceManager &preferences_;
  /// There from initialize() to shutdown(), as the rest of the GUI is.
  SDL_Window *window_ = nullptr;
  SDL_GLContext gl_context_ = nullptr;
  std::string window_title_;
  bool close_requested_ = false;

  /// Where the window goes back to from the full screen set_fullscreen() put
  /// it in.
  std::optional<SDL_Rect> windowed_;

  Layout layout_ = Layout::Default;
  bool focus_editor_ = false;
  /// ImGui keeps the pointer.
  std::string ini_path_;
  ui::styles::ThemeId theme_ = ui::styles::ThemeId::Megatoy;
  float ui_scale_preference_ = ui::scale::kAuto;
  float ui_scale_ = 1.0f;

  void load_layout();
  void build_default_layout(unsigned int dockspace_id);
  void process_event(const SDL_Event &event);
  bool is_window(SDL_WindowID id) const;
  void close_window();
};
