#pragma once

#include "app/context.hpp"
#include "gui/view_state.hpp"

class GuiManager;
class MidiBackend;

namespace ui {

/// The running app with the window it is drawn in.
struct UiContext : AppContext {
  GuiManager &gui;
  ViewState &view;
  MidiBackend *midi = nullptr;
};

} // namespace ui
