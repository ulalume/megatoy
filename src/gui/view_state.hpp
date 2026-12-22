#pragma once

#include "gui/components/midi_keyboard.hpp"
#include "gui/components/patch_lab_window.hpp"
#include "patches/patch_document.hpp"
#include "ym2612/patch.hpp"
#include <functional>
#include <imgui.h>
#include <map>
#include <optional>
#include <string>

namespace ui {

/// What of an operator's envelope is hovered or dragged, on its sliders and
/// its graph.
struct EnvelopeState {
  enum class SliderState {
    None,
    Hover,
    Active,
  };
  static SliderState stronger(SliderState a, SliderState b) {
    return static_cast<int>(a) > static_cast<int>(b) ? a : b;
  }
  SliderState total_level = SliderState::None;
  SliderState attack_rate = SliderState::None;
  SliderState decay_rate = SliderState::None;
  SliderState sustain_level = SliderState::None;
  SliderState sustain_rate = SliderState::None;
  SliderState release_rate = SliderState::None;
  /// The same six as the graph's handles light them. Kept apart from the
  /// sliders' own, which are written and read at different points of the
  /// frame: the graph and the sliders each take the stronger of the two.
  struct HandleLit {
    SliderState total_level = SliderState::None;
    SliderState attack_rate = SliderState::None;
    SliderState decay_rate = SliderState::None;
    SliderState sustain_level = SliderState::None;
    SliderState sustain_rate = SliderState::None;
    SliderState release_rate = SliderState::None;
  } handles;
  /// The six as the other selected operators light them, by slider or by
  /// handle, gathered from the last frame before the operators are drawn.
  HandleLit echoed;
  /// The six as a Quick Edit slider that moves them lights them, for the next
  /// frame's echo.
  HandleLit quick_edit;
  /// A handle on the graph is being dragged, which holds the time axis
  /// still.
  bool handle_active = false;
};

/// What the patch editor keeps for each open document.
struct DocumentUi {
  EnvelopeState envelope_states[4];
  /// The height the operators' frames share, and the tallest drawn so far
  /// this frame, which is the next one's.
  float operator_height = 0.0f;
  float next_operator_height = 0.0f;
  /// An operator took this frame's click. To ImGui its background is as
  /// empty as the window behind it.
  bool operator_click_claimed = false;
  /// The operator whose frame background was pressed, which a drag from
  /// there picks up; -1 when none.
  int background_press_slot = -1;
  /// The operator whose name or background was pressed; released without a
  /// drag, the editor scrolls it fully into view. -1 when none.
  int reveal_press_slot = -1;
  /// The editor window showing the document; 0 until it has one.
  int window_slot = 0;
  /// Whether that window had the focus last frame.
  bool window_focused = false;
  /// The window has been placed for this document.
  bool window_placed = false;
  /// A dock node to move the window into next frame; 0 for none.
  unsigned int dock_target = 0;
  /// The rating being dragged, written once the slider is let go.
  std::optional<int> pending_rating;
  /// The instrument as a Quick Edit drag found it, which every step of the
  /// drag is worked out from.
  std::optional<ym2612::ChannelInstrument> quick_edit_base;
  /// The MML shown for the patch, and the patch it was made from.
  std::string mml;
  std::optional<ym2612::Patch> mml_patch;
};

/// Where the web's Save As menu opens: below the button that asked for it, or
/// at the pointer when a shortcut or another menu did.
struct SaveAsMenuPlace {
  /// Bottom-left of the button just clicked, until the menu opens.
  std::optional<ImVec2> clicked;
  /// The same for the menu now open.
  std::optional<ImVec2> anchor;
};

/// What the library keeps while it is drawn, and between frames.
struct LibraryState {
  /// What was asked for in the tree, done once the tree is no longer being
  /// drawn: it may rebuild the tree. Refers to entries by path only.
  std::function<void()> after_tree;
  /// The entry whose icon is being picked, by path.
  std::string icon_picker_entry;
};

/// What only the drawing keeps from one frame to the next.
struct ViewState {
  std::map<patches::DocumentId, DocumentUi> documents;
  /// The dock node the active document's window was last drawn in; new
  /// documents' windows open there.
  unsigned int editor_dock_id = 0;
  SaveAsMenuPlace save_as_menu;
  LibraryState library;
  MidiKeyboardState midi_keyboard;
  PatchLabState patch_lab;

  DocumentUi &document_ui(patches::DocumentId id) { return documents[id]; }
  /// Drop the entries of documents `is_open` no longer accepts.
  template <typename IsOpen> void prune_documents(IsOpen &&is_open) {
    std::erase_if(documents, [&is_open](const auto &entry) {
      return !is_open(entry.first);
    });
  }
};

} // namespace ui
