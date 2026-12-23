#include "confirmation_dialog.hpp"
#include "app/document_actions.hpp"
#include "gui/patch_save_dialog.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_scale.hpp"
#include "modal.hpp"
#include <algorithm>
#include <imgui.h>
#include <optional>
#include <string>

namespace ui {

namespace {

void render_unsaved_changes(UiContext &ctx) {
  constexpr const char *kTitle = "Unsaved Changes";
  auto &state = ctx.state.confirmation_state;
  const auto document = state.pending_document;
  const bool closing =
      state.operation == AppState::ConfirmationState::Operation::Close;

  const auto modal = begin_modal(kTitle, ModalDismiss::EscapeOrOutsideClick);
  bool cancel = modal.dismissed;
  bool discard = false;
  bool save = false;
  if (modal.visible) {
    dialog_text(state.dialog_message);
    ImGui::Spacing();
    // Discarding stands apart at the left, away from the answers that keep
    // the changes.
    discard = ImGui::Button("Discard Changes");
    ImGui::SameLine(0.0f, ui::scale::px(24.0f));
    const float cancel_width = button_width("Cancel");
    const float save_width =
        std::max(dialog_button_width(), button_width("Save"));
    if (document != 0) {
      align_buttons_right({cancel_width, save_width});
    } else {
      align_buttons_right({cancel_width});
    }
    cancel |= ImGui::Button("Cancel");
    if (document != 0) {
      ImGui::SameLine();
      save = ImGui::Button("Save", ImVec2(save_width, 0));
    }
    if (discard || cancel || save) {
      state.show_unsaved_changes_dialog = false;
      ImGui::CloseCurrentPopup();
    }
    end_modal();
  }

  if (discard) {
    closing ? app::close_document(ctx, document) : app::discard_and_exit(ctx);
  } else if (save) {
    closing ? app::save_and_close_document(ctx, document)
            : app::save_and_exit(ctx, document);
  } else if (cancel && closing) {
    app::reveal_document(ctx, document);
  }

  if (state.show_unsaved_changes_dialog) {
    ImGui::OpenPopup(kTitle);
  }
}

void render_danger_confirmation(
    std::optional<AppState::DangerConfirmation> &danger) {
  if (!danger) {
    return;
  }
  // Doing it is the answer that loses something, so it is the one that has to
  // be asked for explicitly.
  const auto modal = begin_request(danger, danger->title.c_str(),
                                   ModalDismiss::EscapeOrOutsideClick);
  if (!modal.visible) {
    return;
  }
  dialog_text(danger->message);
  if (const auto confirmed =
          end_request(danger, modal, danger->confirm_label.c_str())) {
    confirmed->on_confirm();
  }
}

void render_text_prompt(std::optional<AppState::TextPrompt> &prompt) {
  if (!prompt) {
    return;
  }
  const auto modal =
      begin_request(prompt, prompt->title.c_str(), ModalDismiss::Escape);
  if (!modal.visible) {
    return;
  }
  // Fills the row, less the label ImGui puts to its right.
  name_field(prompt->label.c_str(), nullptr, prompt->text,
             ImGui::GetContentRegionAvail().x -
                 ImGui::CalcTextSize(prompt->label.c_str()).x -
                 ImGui::GetStyle().ItemInnerSpacing.x);
  const std::string error = prompt->validator(prompt->text);
  warning_line(error);
  if (const auto confirmed = end_request(
          prompt, modal, prompt->confirm_label.c_str(), error.empty())) {
    confirmed->on_confirm(confirmed->text);
  }
}

} // namespace

void render_confirmation_dialog(UiContext &ctx) {
  render_unsaved_changes(ctx);
  render_danger_confirmation(ctx.state.danger_confirmation);
  render_text_prompt(ctx.state.text_prompt);
  render_new_patch_prompt(ctx.state.new_patch_prompt);
}

} // namespace ui
