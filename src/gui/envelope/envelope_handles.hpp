#pragma once

#include "ym2612/operator_edit.hpp"

#include <ym2612_eg/handles.hpp>

#include <imgui.h>

namespace ui {

/// The graph's shapes and its drag handles are the library's.
namespace envelope = ym2612_eg::graph;

inline ImVec2 to_imvec(const envelope::Point &point) {
  return ImVec2(point.x, point.y);
}
inline envelope::Point to_point(const ImVec2 &pos) { return {pos.x, pos.y}; }

/// The register a handle write asks for.
inline ym2612::OperatorField field_of(envelope::HandleField field) {
  using envelope::HandleField;
  switch (field) {
  case HandleField::AttackRate:
    return ym2612::OperatorField::AttackRate;
  case HandleField::DecayRate:
    return ym2612::OperatorField::DecayRate;
  case HandleField::SustainLevel:
    return ym2612::OperatorField::SustainLevel;
  case HandleField::SustainRate:
    return ym2612::OperatorField::SustainRate;
  case HandleField::ReleaseRate:
    return ym2612::OperatorField::ReleaseRate;
  case HandleField::TotalLevel:
    break;
  }
  return ym2612::OperatorField::TotalLevel;
}

} // namespace ui
