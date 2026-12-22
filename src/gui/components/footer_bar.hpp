#pragma once

#include "preferences/preference_manager.hpp"

namespace ui {

struct UiContext;

/**
 * Switches `panel`, the soft keyboard's or Patch Lab's, which share one
 * place: showing one hides the other.
 */
void toggle_shared_footer_panel(PreferenceManager::UIPreferences &prefs,
                                bool &panel);

/// The bar along the bottom of the window. Submitted before the dock space
/// is laid out in the next frame, which it takes its height from.
void render_footer_bar(UiContext &ctx);

} // namespace ui
