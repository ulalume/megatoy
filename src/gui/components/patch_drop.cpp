#include "patch_drop.hpp"
#include "app/drop_actions.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/ui_context.hpp"
#include "modal.hpp"
#include <imgui.h>
#include <ranges>

namespace ui {
namespace {
constexpr const char *kInstrumentPopupTitle = "Select Instrument";
} // namespace

// Load failures are announced as status toasts; only the instrument picker
// -- an actual decision -- opens a dialog.
void render_patch_drop_feedback(UiContext &ctx) {
  auto &drop = ctx.state.drop_state;

  if (drop.show_picker_for_multiple_instruments) {
    ImGui::OpenPopup(kInstrumentPopupTitle);
    drop.show_picker_for_multiple_instruments = false;
  }

  // Escape or a click outside cancels: picking nothing means the dropped file
  // is not loaded, which is what Cancel does.
  const auto picker =
      begin_modal(kInstrumentPopupTitle, ModalDismiss::EscapeOrOutsideClick);
  if (!picker.visible) {
    if (!drop.instruments.empty() &&
        !ImGui::IsPopupOpen(kInstrumentPopupTitle)) {
      app::cancel_drop(ctx);
    }
    return;
  }
  Answer answer = Answer::None;
  if (drop.instruments.empty()) {
    // Another file dropped meanwhile took the place of this one.
    ImGui::CloseCurrentPopup();
  } else {
    choice_combo("Instrument", drop.selected_instrument,
                 std::views::iota(0, static_cast<int>(drop.instruments.size())),
                 [&drop](int index) {
                   const auto &name =
                       drop.instruments[static_cast<std::size_t>(index)].name;
                   return name.empty() ? "(No name)" : name.c_str();
                 });
    answer = answer_buttons("Load");
  }
  end_modal();

  if (picker.dismissed || answer == Answer::Cancel) {
    app::cancel_drop(ctx);
  } else if (answer == Answer::Confirm) {
    app::apply_dropped_patch(
        ctx, static_cast<std::size_t>(drop.selected_instrument));
  }
}

} // namespace ui
