#include "support/drawn_app.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace {

/// Every operator fading at `rate`, over and over where it loops.
ym2612::Patch fading_patch(std::uint8_t rate, bool loops) {
  ym2612::Patch patch;
  for (auto &op : patch.instrument.operators) {
    op.attack_rate = 31;
    op.decay_rate = op.sustain_rate = rate;
    op.sustain_level = 15;
    op.release_rate = 8;
    op.ssg_enable = loops;
  }
  return patch;
}

/// The corners of all the envelope graphs draw.
std::vector<float> drawn_graphs() {
  std::vector<float> corners;
  int graphs = 0;
  for (const ImGuiWindow *window : GImGui->Windows) {
    if (window->Active &&
        std::string_view(window->Name).find("EnvelopeImage") !=
            std::string_view::npos) {
      ++graphs;
      for (const ImDrawVert &vertex : window->DrawList->VtxBuffer) {
        corners.insert(corners.end(), {vertex.pos.x, vertex.pos.y});
      }
    }
  }
  CHECK(graphs == 4);
  return corners;
}

TEST_CASE("the time axis moves with an edit but not to another patch") {
  // High enough for the editor not to scroll.
  DrawnApp drawn(ImVec2(1600, 1800));
  auto &session = drawn.app.services.patch_session;
  const auto &root = drawn.app.root;
  const auto slow = fading_patch(4, /*loops=*/false);
  const auto quick = fading_patch(20, /*loops=*/true);
  const auto open = [&](const ym2612::Patch &patch, const char *file) {
    return session.open_or_activate_patch(patch, root / file, /*pinned=*/false);
  };
  const auto next_frame = [&] {
    ImGui::GetIO().DeltaTime = 1.0f / 60.0f;
    drawn.frame();
    return drawn_graphs();
  };
  const auto settled = [&] {
    ImGui::GetIO().DeltaTime = 1.0f;
    drawn.frames(20);
    return drawn_graphs();
  };

  const auto document = open(slow, "slow.dmp");
  const auto slow_graphs = settled();

  // The preview's place is taken by the next patch looked at.
  CHECK(open(quick, "quick.dmp") == document);
  const auto quick_graphs = next_frame();
  CHECK((quick_graphs != slow_graphs));
  CHECK((quick_graphs == settled()));
  // However quickly one follows another.
  for (int i = 0; i < 5; ++i) {
    CHECK(open(slow, "slow.dmp") == document);
    CHECK((next_frame() == slow_graphs));
    CHECK(open(quick, "quick.dmp") == document);
    CHECK((next_frame() == quick_graphs));
  }

  CHECK(open(slow, "slow.dmp") == document);
  CHECK((next_frame() == slow_graphs));
  session.current_patch().instrument = quick.instrument;
  // After a slow build, the first frame may still show the last curve.
  next_frame();
  const auto moving = next_frame();
  CHECK((moving != slow_graphs));
  CHECK((moving != quick_graphs));
  CHECK((settled() == quick_graphs));
}

} // namespace
