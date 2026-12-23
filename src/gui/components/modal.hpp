#pragma once

#include "gui/styles/megatoy_style.hpp"

#include <imgui.h>

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ui {

/// What closes a modal besides its own buttons.
enum class ModalDismiss {
  /// Nothing does. For a question that has to be answered.
  None,
  /// Escape, standing in for the modal's own cancel.
  Escape,
  /// Escape or a click outside. For a modal that only shows things, or asks
  /// a question whose cancel loses nothing -- not one being typed into,
  /// where a stray click would throw the typing away.
  EscapeOrOutsideClick,
};

/// How wide a dialog is unless it says otherwise. Stated rather than fitted:
/// right-aligning buttons measures the width it would otherwise define.
inline constexpr float kDialogWidth = 400.0f;
/// Passed as the height to fit the contents.
inline constexpr float kDialogAutoHeight = -1.0f;

/// What a dialog button gets when its label does not need more.
inline constexpr float kDialogButtonWidth = 120.0f;

/// kDialogButtonWidth at the current interface scale.
float dialog_button_width();

/// The width ImGui will give a button with this label.
float button_width(const char *label);

/// Push the cursor right so a row of buttons of these widths ends flush with
/// the right edge, in the order they are then drawn.
void align_buttons_right(std::initializer_list<float> widths);

struct ModalScope {
  /// Draw the contents, then call end_modal().
  bool visible = false;
  /// Closed this frame without a button. Clean up whatever Cancel cleans up.
  bool dismissed = false;
};

/// Open a modal that centres itself and says how it closed. ImGui never
/// dismisses modals itself, so every way out here is ours to report.
ModalScope
begin_modal(const char *title, ModalDismiss dismiss, float width = kDialogWidth,
            float height = kDialogAutoHeight,
            styles::MegatoyCol background = styles::MegatoyCol::ModalBg);

/// Only when the scope was visible.
void end_modal();

/// A field for a name, with the keyboard once the dialog is there. As
/// ImGui::InputText, with `hint` while it is empty unless that is null.
bool name_field(const char *label, const char *hint, std::string &name,
                float width, ImGuiInputTextFlags flags = 0);

/// A dialog's warning under its fields. The line is there when there is
/// nothing to say too, so the dialog keeps its height as a warning comes and
/// goes.
void warning_line(std::string_view message);

/**
 * A modal for work that cannot be stopped and reports only its end: `title`
 * and `detail` over a bar that keeps moving. Closed on the frame `finished`
 * is true, shown while `active`.
 */
void progress_modal(const char *popup_id, bool finished, bool active,
                    const char *title, const char *detail);

enum class Answer { None, Cancel, Confirm };

/// Cancel and the confirming button at a dialog's right edge, the popup closed
/// by either. The confirming one widens with its label.
Answer answer_buttons(const char *confirm_label, bool can_confirm = true);

/// begin_modal() for what `request` asks, if it asks anything: opened anew for
/// each request, also while the dialog is shown for another.
template <typename Request>
ModalScope begin_request(std::optional<Request> &request, const char *title,
                         ModalDismiss dismiss, float width = kDialogWidth) {
  if (!request) {
    return {};
  }
  if (!std::exchange(request->shown, true)) {
    ImGui::OpenPopup(title);
  }
  return begin_modal(title, dismiss, width);
}

/// The answer buttons and end_modal(). `confirmed` stands in for the confirming
/// button. An answered request is taken out, and returned when confirmed: what
/// it leads to may make the next one.
template <typename Request>
std::optional<Request>
end_request(std::optional<Request> &request, const ModalScope &modal,
            const char *confirm_label, bool can_confirm = true,
            bool confirmed = false) {
  ImGui::Spacing();
  Answer answer = answer_buttons(confirm_label, can_confirm);
  if (answer == Answer::None && confirmed && can_confirm) {
    answer = Answer::Confirm;
    ImGui::CloseCurrentPopup();
  }
  end_modal();
  if (modal.dismissed || answer == Answer::Cancel) {
    request.reset();
  }
  return answer == Answer::Confirm ? std::exchange(request, std::nullopt)
                                   : std::nullopt;
}

/// A dialog's prose: wrapped to the space left on the line, each wrapped line
/// starting where the first did, and the lines spaced further apart than
/// ImGui's, which sets them at the font's height.
void dialog_text(std::string_view text);

} // namespace ui
