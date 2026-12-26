#pragma once

#include <vector>

struct ImGuiDockNode;

namespace ui::layouts {

/// The dock space's groups shown along the window's top, left to right.
std::vector<ImGuiDockNode *> top_nodes();

/// The group at the top left and the one at the top right, which may be the
/// same; nullptr before the dock space is laid out.
ImGuiDockNode *top_left_node();
ImGuiDockNode *top_right_node();

/// The editors' group at the top left, beside the library or at the
/// window's left without it; the dock space's central group before the
/// dock space is laid out.
ImGuiDockNode *top_left_editor_node();

/**
 * Whether the window is too narrow for the library beside the editor.
 * The browser then folds away, the waveform goes above the keyboard, and the
 * panels' tabs show only their icons.
 */
bool window_is_narrow();

/// Docks the default arrangement into the empty dockspace `dockspace_id`.
void build_default_layout(unsigned int dockspace_id);

/**
 * Puts the waveform above the keyboard's area while the window is too narrow
 * for the library beside the editor, and back beside it once there is
 * room. Called before the dockspace is submitted.
 */
void fit_footer_to_width();

/**
 * While the waveform is above the keyboard, hands its height to the patch
 * editor when it is closed and takes it back when it is shown, so the
 * keyboard keeps its own. `waveform_shown` is its preference. Called before
 * the dockspace is submitted.
 */
void fit_footer_to_waveform(bool waveform_shown);

/// Keeps the library above and the waveform below equally wide, whichever's
/// divider is dragged and whether or not each shows. As the window narrows,
/// that column narrows before the rest, each down to its least width, and below
/// the two together the library folds away. Called before the dock space is
/// submitted.
void fit_columns_to_width();

/// The library's least width beside the editor, and its width folded.
float library_min_width();

/// The colour of the divider between `split`'s two parts while it is pointed at
/// or held, 0 at rest. The library's and the waveform's light up as one.
unsigned int divider_color(const ImGuiDockNode &split);

/// Draws the library's and the waveform's divider as one line, the room between
/// the two included, while it is lit. Where it meets the divider between them,
/// the pointer holds both.
void end_frame();

/// Whether the library's and the waveform's divider was let go far enough in to
/// close them since this was last asked.
bool take_column_dragged_shut();

} // namespace ui::layouts
