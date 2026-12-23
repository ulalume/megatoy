#pragma once

#include "audio/channel_allocator.hpp"
#include "gui/envelope/envelope_handles.hpp"
#include "gui/view_state.hpp"
#include "ym2612/types.hpp"
#include <cstdint>
#include <imgui.h>

namespace ui {

/// The radius of an envelope's drag handles, on the operator graphs and the
/// Quick Edit sketch alike, before the interface's scale.
inline constexpr float kEnvelopeHandleRadius = 11.9f;

/// How the last item, a slider or a handle, is touched.
SliderState last_item_state();

/// Colours the frame of the slider drawn next as `lit` by something else that
/// sets its value. Closed by ImGui::PopStyleColor().
void push_lit_frame(SliderState lit);

/// A lit level, such as TL or SL: a dashed rule across at `y`, on the
/// operator graphs and the Quick Edit sketch alike.
void draw_level_rule(ImDrawList *draw_list, float y, float left, float right);

/// The notes the chip is sounding, newest first, timed against the audio
/// thread's own clock. Gathered once a frame, so all four graphs draw the same
/// instant.
struct EnvelopeVoices {
  struct Voice {
    /// The allocator's own key-on counter, which is what tells one note from
    /// the next on the same channel. Zero for a channel that never sounded.
    uint64_t sequence = 0;
    int midi_note = 0;
    double since_key_on_ms = 0.0;
    /// Negative while the key is still down.
    double since_key_off_ms = -1.0;
    /// 1 for the newest voice, progressively less for the ones before it.
    float recency = 1.0f;
  };
  int count = 0;
  Voice items[6]{};
};

/// Turn the audio thread's publication into elapsed times and a recency
/// order. Voices whose release finished long ago are dropped here.
EnvelopeVoices collect_envelope_voices(const VoiceActivityFrame &frame);

/**
 * The graph, and where the drag handles on it belong: nowhere unless the
 * pointer is over it, its operator is `selected` or `state` says one is held,
 * which also holds the axis still. Its window is left open for the handles,
 * as they could not be hovered in another: end_envelope_image() closes it.
 */
envelope::EnvelopeHandles render_envelope_image(
    const ym2612::OperatorSettings &op, const EnvelopeState &state, ImVec2 size,
    const EnvelopeVoices &voices, bool carrier, bool selected);

/// One handle, in the colour of the stretch it belongs to and brighter under
/// the pointer, exactly as that stretch itself lights up.
void draw_envelope_handle(const envelope::EnvelopeHandles &handles,
                          envelope::HandleIndex handle, SliderState state);

void end_envelope_image();
} // namespace ui
