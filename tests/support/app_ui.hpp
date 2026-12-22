#pragma once

#include "gui/gui_manager.hpp"
#include "gui/ui_context.hpp"
#include "support/app.hpp"

/// What draws `app`, without a window.
struct AppUi {
  explicit AppUi(App &app)
      : gui(app.services.preference_manager),
        context{{app.services, app.state}, gui, view} {}

  GuiManager gui;
  ui::ViewState view;
  ui::UiContext context;
};
