#include "gui/components/envelope_image.hpp"
#include "gui/window_title.hpp"
#include "support/drawn_app.hpp"

#include <map>
#include <set>
#include <string>

namespace {

/// The middle of every register, so that a drag either way changes it.
ym2612::Patch middling_patch(bool ssg) {
  ym2612::Patch patch;
  patch.channel.amplitude_modulation_sensitivity = 2;
  patch.channel.frequency_modulation_sensitivity = 3;
  patch.instrument.algorithm = 4;
  patch.instrument.feedback = 4;
  for (auto &op : patch.instrument.operators) {
    op.attack_rate = op.decay_rate = 18;
    op.sustain_rate = 12;
    op.release_rate = 7;
    op.sustain_level = 4;
    op.total_level = 40;
    op.key_scale = 1;
    op.multiple = 7;
    op.detune = 2;
    op.ssg_enable = ssg;
    op.ssg_type_envelope_control = 3;
  }
  return patch;
}

bool in_editor(const ImGuiItem &item) {
  return item.window.find(ui::panel_window_id(ui::PATCH_EDITOR_TITLE)) !=
             std::string::npos &&
         item.rect.GetArea() > 0.0f;
}

/// The middle of each widget of the patch editor, by ID. A graph makes only the
/// handle nearest the pointer, so the pointer goes all over the graphs.
std::map<ImGuiID, ImVec2> editor_widgets(DrawnApp &drawn) {
  std::map<ImGuiID, ImVec2> centres;
  std::vector<ImRect> graphs;
  const auto collect = [&] {
    drawn.frame();
    for (const ImGuiItem &item : imgui_items()) {
      if (in_editor(item)) {
        centres.try_emplace(item.id, item.rect.GetCenter());
        if (graphs.size() < 4 && item.is("EnvelopeImage")) {
          graphs.push_back(item.rect);
        }
      }
    }
  };
  collect();
  CHECK(graphs.size() == 4);
  for (const ImRect &graph : graphs) {
    for (float y = 0.1f; y < 1.0f; y += 0.2f) {
      for (float x = 0.025f; x < 1.0f; x += 0.05f) {
        drawn.point_at(ImVec2(graph.Min.x + graph.GetWidth() * x,
                              graph.Min.y + graph.GetHeight() * y));
        collect();
      }
    }
  }
  return centres;
}

/// Drags once from `from`, which makes one undo step if it changes the patch
/// and none if not, and takes it back. The name of the step and the patch as
/// the drag left it.
std::pair<std::string, ym2612::Patch> drag_and_undo(DrawnApp &drawn,
                                                    ImVec2 from, ImVec2 to) {
  auto &session = drawn.app.services.patch_session;
  auto &history = drawn.app.services.history();
  const auto before = session.current_patch();
  CHECK(!history.can_undo());
  drawn.drag(from, to);
  const std::string name(history.undo_label());
  const auto dragged = session.current_patch();
  DOCTEST_CAPTURE(name);
  CHECK(history.can_undo() == (dragged != before));
  if (history.can_undo()) {
    drawn.press(ImGuiKey_Z, {ImGuiMod_Ctrl});
  }
  CHECK(!history.can_undo());
  CHECK((session.current_patch() == before));
  return {name, dragged};
}

// In one case, as only one app can be drawn.
TEST_CASE("a drag of any slider or envelope handle makes one undo step") {
  // High enough for the editor not to scroll.
  DrawnApp drawn(ImVec2(1600, 1800));
  // What eases into its place is there in the next frame.
  ImGui::GetIO().DeltaTime = 1.0f;
  drawn.app.state.prefs.show_quick_edit = true;
  drawn.frames(5);

  // How many widgets made a step of each name.
  std::map<std::string, int> steps;
  for (const bool ssg : {false, true}) {
    drawn.app.services.patch_session.current_patch() = middling_patch(ssg);
    drawn.frames(3);
    for (const auto &[id, centre] : editor_widgets(drawn)) {
      // Let go outside, where a button does not take it for a click.
      ++steps[drag_and_undo(drawn, centre,
                            ImVec2(centre.x - 400.0f, centre.y - 400.0f))
                  .first];
    }
  }
  steps.erase("");

  std::map<std::string, int> expected;
  for (const char *name :
       {"Algorithm", "Amplitude Modulation Sensitivity",
        "Frequency Modulation Sensitivity", "OP1 Feedback", "Quick Edit Volume",
        "Quick Edit Brightness", "Quick Edit Attack", "Quick Edit Decay",
        "Quick Edit Release"}) {
    expected[name] = 2;
  }
  for (const std::string op : {"OP1 ", "OP2 ", "OP3 ", "OP4 "}) {
    for (const char *name :
         {"Total Level", "Attack Rate", "Decay Rate", "Sustain Level",
          "Key Scale", "Multiple", "Detune", "Attack Peak", "Decay Knee"}) {
      expected[op + name] = 2;
    }
    // A slider and a handle.
    expected[op + "Sustain Rate"] = expected[op + "Release Rate"] = 4;
    // Disabled while SSG-EG is off.
    expected[op + "SSG EG Type"] = 1;
  }
  DOCTEST_CHECK(steps == expected);

  // The sketch is one widget: the same drag anywhere in it moves one of its
  // three handles or none, so it leaves three patches.
  ImRect sketch;
  for (const ImGuiItem &item : imgui_items()) {
    if (item.is("##quick_edit_sketch")) {
      sketch = item.rect;
    }
  }
  const float step = ui::scale::px(ui::kEnvelopeHandleRadius);
  std::set<std::string> dragged;
  for (float y = sketch.Min.y + 1.0f; y < sketch.Max.y; y += step) {
    for (float x = sketch.Min.x + 1.0f; x < sketch.Max.x; x += step) {
      const auto [name, patch] =
          drag_and_undo(drawn, ImVec2(x, y), ImVec2(x - 20.0f, y + 10.0f));
      if (!name.empty()) {
        CHECK(name == "Quick Edit Envelope");
        dragged.insert(patch.hash());
      }
    }
  }
  DOCTEST_CHECK(dragged.size() == 3);
}

} // namespace
