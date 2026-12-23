#include "gui/components/operator_editor.hpp"
#include "gui/components/patch_editor.hpp"
#include "support/app.hpp"
#include "support/app_ui.hpp"
#include "support/test.hpp"

namespace {

using SliderState = ui::EnvelopeState::SliderState;
using ym2612::OperatorField;

/// How `field` is lit in one of the sets of an operator's state.
template <class Set> SliderState &lit(Set &set, OperatorField field) {
  switch (field) {
  case OperatorField::TotalLevel:
    return set.total_level;
  case OperatorField::AttackRate:
    return set.attack_rate;
  case OperatorField::DecayRate:
    return set.decay_rate;
  case OperatorField::SustainLevel:
    return set.sustain_level;
  case OperatorField::SustainRate:
    return set.sustain_rate;
  default:
    return set.release_rate;
  }
}

template <class Set> bool dark(Set &set) {
  for (int field = 0; field < 6; ++field) {
    if (lit(set, static_cast<OperatorField>(field)) != SliderState::None) {
      return false;
    }
  }
  return true;
}

TEST_CASE("the operators selected light what one of them lights") {
  App app;
  AppUi window{app};
  ui::DocumentUi drawn_ui;
  app::OperatorEdit edit;
  const ui::DrawnDocument drawn{window.context,
                                app.services.patch_session.active_document(),
                                drawn_ui, edit};
  auto &states = drawn_ui.envelope_states;
  // By its slider, and by its handle.
  lit(states[0], OperatorField::TotalLevel) = SliderState::Hover;
  lit(states[1].handles, OperatorField::AttackRate) = SliderState::Active;
  ui::echo_selection_highlights(drawn);
  for (int slot = 0; slot < 4; ++slot) {
    CHECK(dark(states[slot].echoed));
  }
  for (const int slot : {0, 1, 3}) {
    edit.selection.extend(slot);
  }
  ui::echo_selection_highlights(drawn);
  CHECK(lit(states[0].echoed, OperatorField::TotalLevel) == SliderState::None);
  CHECK(lit(states[0].echoed, OperatorField::AttackRate) ==
        SliderState::Active);
  CHECK(lit(states[1].echoed, OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[1].echoed, OperatorField::AttackRate) == SliderState::None);
  CHECK(dark(states[2].echoed));
  CHECK(lit(states[3].echoed, OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[3].echoed, OperatorField::AttackRate) ==
        SliderState::Active);

  // The strongest counts, and what a slider lit stays its own.
  lit(states[1], OperatorField::TotalLevel) = SliderState::Active;
  lit(states[3].handles, OperatorField::TotalLevel) = SliderState::Hover;
  ui::echo_selection_highlights(drawn);
  CHECK(lit(states[0].echoed, OperatorField::TotalLevel) ==
        SliderState::Active);
  CHECK(lit(states[1].echoed, OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[3].echoed, OperatorField::TotalLevel) ==
        SliderState::Active);
  CHECK(lit(states[0], OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[1], OperatorField::TotalLevel) == SliderState::Active);

  // What is let go of goes dark on the others.
  states[0] = states[1] = states[3] = {};
  ui::echo_selection_highlights(drawn);
  for (int slot = 0; slot < 4; ++slot) {
    CHECK(dark(states[slot].echoed));
  }
}

TEST_CASE("Quick Edit lights an operator for one frame, selected or not") {
  App app;
  AppUi window{app};
  ui::DocumentUi drawn_ui;
  app::OperatorEdit edit;
  const ui::DrawnDocument drawn{window.context,
                                app.services.patch_session.active_document(),
                                drawn_ui, edit};
  auto &states = drawn_ui.envelope_states;
  edit.selection.select_only(0);
  edit.selection.extend(1);

  lit(states[0].quick_edit, OperatorField::DecayRate) = SliderState::Active;
  lit(states[2].quick_edit, OperatorField::SustainLevel) = SliderState::Hover;
  lit(states[1], OperatorField::DecayRate) = SliderState::Hover;
  ui::echo_selection_highlights(drawn);
  CHECK(lit(states[0].echoed, OperatorField::DecayRate) == SliderState::Active);
  // It is not passed on to the rest of the selection.
  CHECK(lit(states[1].echoed, OperatorField::DecayRate) == SliderState::None);
  CHECK(lit(states[2].echoed, OperatorField::SustainLevel) ==
        SliderState::Hover);

  ui::echo_selection_highlights(drawn);
  CHECK(lit(states[0].echoed, OperatorField::DecayRate) == SliderState::Hover);
  CHECK(lit(states[2].echoed, OperatorField::SustainLevel) ==
        SliderState::None);
}

} // namespace
