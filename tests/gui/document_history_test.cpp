#include "app/document_actions.hpp"
#include "app/frame.hpp"
#include "gui/components/operator_commands.hpp"
#include "gui/input/history_shortcuts.hpp"
#include "gui/view_state.hpp"
#include "support/app.hpp"
#include "support/headless_imgui.hpp"
#include "support/test.hpp"

#include <imgui_internal.h>
#include <string>

namespace {

void edit(AppContext &context, const std::string &label,
          void (*apply)(ym2612::Patch &)) {
  app::begin_change(context, label, label);
  apply(context.services.patch_session.current_patch());
  app::commit_change(context);
}

/// Undo pressed while a control is held leaves the change it is making, which
/// becomes a step as it is let go of.
TEST_CASE("shortcuts wait for a held control") {
  App app;
  auto &context = app.context;
  const HeadlessImGui gui;
  auto &io = ImGui::GetIO();
  io.ConfigInputTrickleEventQueue = false;
  const auto press_undo = [&](bool holding) {
    for (const bool down : {true, false}) {
      io.AddKeyEvent(ImGuiMod_Ctrl, down);
      io.AddKeyEvent(ImGuiKey_Z, down);
      ImGui::NewFrame();
      if (holding) {
        ImGui::SetActiveID(1, ImGui::GetCurrentWindow());
      }
      ui::handle_history_shortcuts(context);
      ImGui::ClearActiveID();
      ImGui::EndFrame();
    }
  };

  auto &feedback =
      context.services.patch_session.current_patch().instrument.feedback;
  feedback = 1;
  edit(context, "First",
       [](ym2612::Patch &patch) { patch.instrument.feedback = 2; });
  app::begin_change(context, "Second", "Second");
  feedback = 3;
  press_undo(/*holding=*/true);
  CHECK(feedback == 3);
  app::commit_change(context);
  CHECK(context.services.history().undo_label() == "Second");
  press_undo(/*holding=*/false);
  CHECK(feedback == 2);
}

TEST_CASE("rejected operator paste preserves undo and redo") {
  App app;
  auto &context = app.context;
  const HeadlessImGui gui;
  std::string text = "31 20 10 8 6 40 2 3 1 0\n";
  auto &platform = ImGui::GetPlatformIO();
  platform.Platform_ClipboardUserData = &text;
  platform.Platform_GetClipboardTextFn = [](ImGuiContext *) -> const char * {
    return static_cast<std::string *>(
               ImGui::GetPlatformIO().Platform_ClipboardUserData)
        ->c_str();
  };
  auto &session = context.services.patch_session;
  auto &manager = context.services.history();
  manager.clear();
  session.current_patch().instrument.operators[0].attack_rate = 1;
  session.mark_as_clean();
  const auto original = session.capture_snapshot();
  ui::OperatorEditState state;
  state.selection.select_only(0);
  ym2612::OperatorClipboard clipboard;
  ui::OperatorCommandContext command{
      session.current_patch().instrument, state, clipboard,
      [&context](const std::string &label) {
        app::begin_change(context, label, "");
      },
      [&context] { app::commit_change(context); }};
  ui::paste_operator_command(command);
  const auto pasted = session.capture_snapshot();
  CHECK(pasted != original);
  CHECK(manager.undo_label() == "Paste to OP1");
  text = "1 2 malformed";
  ui::paste_operator_command(command);
  CHECK(session.capture_snapshot() == pasted);
  app::undo(context);
  CHECK(session.capture_snapshot() == original);
  CHECK(!session.is_modified());
  CHECK(!manager.can_undo());
  ui::paste_operator_command(command);
  CHECK(manager.redo_label() == "Paste to OP1");
  app::redo(context);
  CHECK(session.capture_snapshot() == pasted);
}

TEST_CASE("each document has its own history") {
  App app;
  auto &context = app.context;
  auto &services = app.services;
  auto &session = services.patch_session;

  const auto first = session.active_document_id();
  session.current_patch().instrument.feedback = 1;
  session.mark_as_clean();
  ym2612::Patch other;
  other.instrument.algorithm = 2;
  const auto second = session.open_document(other, {});

  edit(context, "Feedback",
       [](ym2612::Patch &patch) { patch.instrument.feedback = 4; });
  CHECK(services.history().can_undo());
  CHECK(services.history().undo_label() == "Feedback");

  CHECK(session.activate(second));
  CHECK(!services.history().can_undo());
  edit(context, "Algorithm",
       [](ym2612::Patch &patch) { patch.instrument.algorithm = 6; });
  CHECK(services.history().undo_label() == "Algorithm");

  app::undo(context);
  CHECK(session.find_document(second)->patch().instrument.algorithm == 2);
  CHECK(session.find_document(first)->patch().instrument.feedback == 4);
  CHECK(services.history().can_redo());

  CHECK(session.activate(first));
  CHECK(services.history().undo_label() == "Feedback");
  CHECK(!services.history().can_redo());
  app::undo(context);
  CHECK(session.find_document(first)->patch().instrument.feedback == 1);
  CHECK(!session.find_document(first)->is_modified());
  CHECK(session.find_document(second)->patch().instrument.algorithm == 2);

  CHECK(session.activate(second));
  app::redo(context);
  CHECK(session.find_document(second)->patch().instrument.algorithm == 6);
  CHECK(session.find_document(first)->patch().instrument.feedback == 1);

  // Editor state is kept per document too; the operator clipboard is not.
  ui::ViewState view;
  view.document_ui(first).operator_edit.selection.select_only(1);
  view.document_ui(second).operator_edit.selection.select_only(3);
  view.document_ui(second).envelope_states[2].handle_active = true;
  CHECK(view.document_ui(first).operator_edit.selection.primary == 1);
  CHECK(view.document_ui(second).operator_edit.selection.primary == 3);
  CHECK(!view.document_ui(first).envelope_states[2].handle_active);

  // What a closed document kept goes with it.
  CHECK(session.close_document(second));
  app::begin_frame(context);
  view.prune_documents([&session](patches::DocumentId id) {
    return session.find_document(id) != nullptr;
  });
  CHECK(services.histories.size() == 1);
  CHECK(services.histories.count(first) == 1);
  CHECK(view.documents.size() == 1);
  CHECK(view.documents.count(first) == 1);
}

/// Each document is drawn in a window of its own, any of which can be the
/// one edited or undone in.
TEST_CASE("a change on another document makes it the active one") {
  App app;
  auto &context = app.context;
  auto &session = app.services.patch_session;
  auto &histories = app.services.histories;
  const auto first = session.active_document_id();
  ym2612::Patch other;
  other.instrument.algorithm = 2;
  const auto second = session.open_document(other, {});
  const auto algorithm = [&] {
    return session.find_document(second)->patch().instrument.algorithm;
  };
  CHECK(session.active_document_id() == first);

  // The edit left open on the first document is dropped, not its contents.
  app::begin_change(context, "Feedback", "Feedback");
  session.current_patch().instrument.feedback = 5;
  app::begin_change(context, second, "Algorithm", {});
  CHECK(session.active_document_id() == second);
  session.find_document(second)->patch().instrument.algorithm = 6;
  app::commit_change(context);
  CHECK(histories[second].undo_label() == "Algorithm");
  CHECK(!histories[first].can_undo());
  CHECK(session.find_document(first)->patch().instrument.feedback == 5);

  CHECK(session.activate(first));
  app::undo(context, second);
  CHECK(session.active_document_id() == second);
  CHECK(algorithm() == 2);
  CHECK(session.activate(first));
  app::redo(context, second);
  CHECK(session.active_document_id() == second);
  CHECK(algorithm() == 6);
  CHECK(!histories[first].can_undo());
}

} // namespace
