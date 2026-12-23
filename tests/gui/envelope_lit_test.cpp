#include "gui/components/operator_editor.hpp"
#include "gui/components/patch_editor.hpp"
#include "support/app.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/test.hpp"

namespace {

using ui::SliderState;
using ym2612::OperatorField;

SliderState &lit(ui::EnvelopeLit &set, OperatorField field) {
  return set[ym2612::field_index(field)];
}

bool dark(const ui::EnvelopeLit &set) { return set == ui::EnvelopeLit{}; }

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
  lit(states[0].own, OperatorField::TotalLevel) = SliderState::Hover;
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
  lit(states[1].own, OperatorField::TotalLevel) = SliderState::Active;
  lit(states[3].handles, OperatorField::TotalLevel) = SliderState::Hover;
  ui::echo_selection_highlights(drawn);
  CHECK(lit(states[0].echoed, OperatorField::TotalLevel) ==
        SliderState::Active);
  CHECK(lit(states[1].echoed, OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[3].echoed, OperatorField::TotalLevel) ==
        SliderState::Active);
  CHECK(lit(states[0].own, OperatorField::TotalLevel) == SliderState::Hover);
  CHECK(lit(states[1].own, OperatorField::TotalLevel) == SliderState::Active);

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
  lit(states[1].own, OperatorField::DecayRate) = SliderState::Hover;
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

TEST_CASE("an operator folded to its graph is no longer lit") {
  App app;
  AppUi window{app};
  HeadlessImGui imgui;
  ui::DocumentUi drawn_ui;
  app::OperatorEdit edit;
  const ui::DrawnDocument drawn{window.context,
                                app.services.patch_session.active_document(),
                                drawn_ui, edit};
  auto &state = drawn_ui.envelope_states[1];
  lit(state.own, OperatorField::TotalLevel) = SliderState::Active;
  lit(state.handles, OperatorField::AttackRate) = SliderState::Active;
  ImGui::NewFrame();
  ImGui::Begin("Operators");
  ui::render_operator_editor(drawn, 1, {}, true);
  ImGui::Spacing();
  ImGui::End();
  ImGui::Render();
  CHECK(dark(state.own));
  CHECK(dark(state.handles));
}

} // namespace
