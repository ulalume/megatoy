#pragma once

#include "preferences/theme.hpp"

namespace ui::styles {

ThemeId current_theme();

/**
 * Rebuild the whole style: base metrics, then theme colours, then scale.
 *
 * ScaleAllSizes multiplies what it finds, so the metrics have to start from
 * their unscaled values every time.
 */
void apply_style(ThemeId id, float scale);

} // namespace ui::styles
