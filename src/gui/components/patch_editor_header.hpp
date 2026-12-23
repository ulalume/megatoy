#pragma once

#include "patch_editor.hpp"

namespace ui {

/// A document's header, beside the patch's icon: the save buttons, the path,
/// the rating, the LFO's sensitivities and the algorithm, the last two under
/// the icon where the window is narrow.
void render_document_header(const DrawnDocument &drawn, bool is_active);

} // namespace ui
