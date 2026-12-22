#pragma once

#include "app/context.hpp"
#include "gui/view_state.hpp"

class GuiManager;
class MidiInputManager;

namespace ui {

/// The running app with the window it is drawn in.
struct UiContext : AppContext {
  GuiManager &gui;
  ViewState &view;
  MidiInputManager *midi = nullptr;
};

} // namespace ui
