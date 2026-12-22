#include "app/document_actions.hpp"
#include "app/operator_commands.hpp"
#include "core/status.hpp"
#include "gui/components/operator_commands.hpp"
#include "support/app.hpp"
#include "support/headless_imgui.hpp"
#include "support/test.hpp"
#include "ym2612/operator_text.hpp"
#include "ym2612/patch.hpp"

#include <string>
#include <vector>

namespace {

/// Keeps the rows it is given, choosing none.
class RecordedMenu final : public ui::MenuBuilder {
public:
  struct Row {
    std::string label;
    bool enabled;
  };
  std::vector<Row> rows;

  bool begin_menu(const char *, bool) override { return false; }
  void end_menu() override {}
  bool item(const char *label, const char *, bool, bool enabled,
            const char *) override {
    rows.push_back({label, enabled});
    return false;
  }
  void separator() override {}
  void disabled_hint(const char *) override {}
};

struct TestEnvironment : App, HeadlessImGui {
  patches::PatchDocument &document = services.patch_session.active_document();
  ym2612::ChannelInstrument &instrument = document.patch().instrument;
  app::OperatorSelection &selection =
      app::operator_edit(context, document).selection;
  ym2612::OperatorClipboard &clipboard = state.operator_clipboard;
  std::string text;
  bool clipboard_available = true;

  TestEnvironment() {
    auto &platform = ImGui::GetPlatformIO();
    platform.Platform_ClipboardUserData = this;
    platform.Platform_GetClipboardTextFn = [](ImGuiContext *) -> const char * {
      auto &env = *static_cast<TestEnvironment *>(
          ImGui::GetPlatformIO().Platform_ClipboardUserData);
      return env.clipboard_available ? env.text.c_str() : nullptr;
    };
    platform.Platform_SetClipboardTextFn = [](ImGuiContext *,
                                              const char *text) {
      auto &env = *static_cast<TestEnvironment *>(
          ImGui::GetPlatformIO().Platform_ClipboardUserData);
      env.text = text;
    };
    instrument.feedback = 6;
    instrument.algorithm = 3;
    for (int slot = 0; slot < 4; ++slot) {
      auto &op = ym2612::operator_at(instrument, slot);
      op.attack_rate = static_cast<uint8_t>(slot + 10);
      op.total_level = static_cast<uint8_t>(slot * 20);
      op.multiple = static_cast<uint8_t>(slot + 1);
      op.ssg_enable = true;
      op.ssg_type_envelope_control = static_cast<uint8_t>(slot);
      op.amplitude_modulation_enable = true;
      op.enable = slot % 2 == 0;
    }
    megatoy::status::clear();
  }

  ~TestEnvironment() { megatoy::status::clear(); }

  void copy() { ui::copy_operators(context, document); }
  void paste() { ui::paste_operators(context, document); }
  void swap() { app::swap_operators(context, document); }

  std::vector<RecordedMenu::Row> menu() {
    RecordedMenu menu;
    ui::operator_command_items(menu, context, document);
    return menu.rows;
  }
  bool can_paste() { return menu()[1].enabled; }

  /// The undo steps of `id`, the first change first.
  std::vector<std::string> steps(patches::DocumentId id) {
    const auto &history = services.histories[id];
    std::vector<std::string> labels;
    while (history.can_undo()) {
      labels.emplace(labels.begin(), history.undo_label());
      app::undo(context, id);
    }
    while (history.can_redo()) {
      app::redo(context, id);
    }
    return labels;
  }
  std::vector<std::string> steps() { return steps(document.id()); }
};

using Steps = std::vector<std::string>;

void check_notice(megatoy::status::Severity severity, const std::string &text) {
  const auto notices = megatoy::status::entries();
  CHECK(!notices.empty());
  CHECK(notices.back().severity == severity);
  CHECK(notices.back().message == text);
}

void check_pasted(const ym2612::OperatorSettings &actual,
                  ym2612::OperatorSettings source, bool enabled) {
  source.enable = enabled;
  CHECK(actual == source);
}

TEST_CASE("labels and availability follow the selection") {
  TestEnvironment env;
  auto menu = env.menu();
  CHECK(menu.size() == 3);
  CHECK(menu[0].label == "Copy Operator");
  CHECK(!menu[0].enabled);
  CHECK(menu[1].label == "Paste Operator");
  CHECK(!menu[1].enabled);
  CHECK(menu[2].label == "Swap Operators");
  CHECK(!menu[2].enabled);
  env.selection.select_only(2);
  env.selection.extend(0);
  menu = env.menu();
  CHECK(menu[0].label == "Copy OP1, OP3");
  CHECK(menu[0].enabled);
  CHECK(menu[1].label == "Paste to OP1, OP3");
  CHECK(!menu[1].enabled);
  CHECK(menu[2].label == "Swap OP1 and OP3");
  CHECK(menu[2].enabled);
}

TEST_CASE("the selection goes with the patch it was made in") {
  TestEnvironment env;
  env.selection.select_only(2);
  auto &edit = app::operator_edit(env.context, env.document);
  edit.baseline.active = true;
  CHECK(app::operator_edit(env.context, env.document).selection.primary == 2);
  env.document.set_selection_path("another.dmp");
  app::operator_edit(env.context, env.document);
  CHECK(env.selection.empty());
  CHECK(!edit.baseline.active);
}

TEST_CASE("copy without a selection preserves both clipboards") {
  TestEnvironment env;
  env.clipboard = ym2612::copy_operator(env.instrument, 0);
  env.text = "other application";
  env.copy();
  CHECK(env.clipboard.has_value);
  CHECK(env.clipboard.op == ym2612::operator_at(env.instrument, 0));
  CHECK(env.clipboard.feedback == 6);
  CHECK(env.text == "other application");
  CHECK(env.steps().empty());
  check_notice(megatoy::status::Severity::Warning,
               "Select an operator to copy.");
}

TEST_CASE("copy exports selected rows in display order") {
  TestEnvironment env;
  const auto original = env.instrument;
  env.selection.select_only(3);
  env.selection.extend(1);
  env.copy();
  CHECK(env.text ==
        ym2612::format_operator_line(ym2612::operator_at(original, 1), 1) +
            ym2612::format_operator_line(ym2612::operator_at(original, 3), 3));
  CHECK(env.clipboard.text == env.text);
  CHECK(env.clipboard.op == ym2612::operator_at(original, 1));
  CHECK(!env.clipboard.feedback);
  CHECK(env.instrument == original);
  CHECK(env.steps().empty());
  check_notice(megatoy::status::Severity::Info, "Copied OP2, OP4.");
}

TEST_CASE("multi operator copy pastes distinct rows") {
  TestEnvironment env;
  const auto original = env.instrument;
  env.selection.select_only(3);
  env.selection.extend(0);
  env.copy();
  env.selection.select_only(2);
  env.selection.extend(1);
  env.paste();
  check_pasted(ym2612::operator_at(env.instrument, 1),
               ym2612::operator_at(original, 0), false);
  check_pasted(ym2612::operator_at(env.instrument, 2),
               ym2612::operator_at(original, 3), true);
  CHECK(env.instrument.feedback == original.feedback);
  CHECK((env.steps() == Steps{"Paste to OP2, OP3"}));
}

TEST_CASE("own single copy restores feedback only at op1") {
  TestEnvironment env;
  env.selection.select_only(0);
  env.copy();
  const auto source = env.clipboard.op;
  env.instrument.feedback = 1;
  env.selection.select_only(1);
  env.paste();
  CHECK(env.instrument.feedback == 1);
  check_pasted(ym2612::operator_at(env.instrument, 1), source, false);
  env.selection.select_only(0);
  env.selection.extend(3);
  CHECK(env.can_paste());
  const auto original = env.instrument;
  env.paste();
  CHECK(env.instrument.feedback == 6);
  check_pasted(ym2612::operator_at(env.instrument, 3), source, false);
  const auto changed = env.instrument;
  app::undo(env.context);
  CHECK(env.instrument == original);
  app::redo(env.context);
  CHECK(env.instrument == changed);
  CHECK((env.steps() == Steps{"Paste to OP2", "Paste to OP1, OP4"}));
}

TEST_CASE("external single row fills selected slots and preserves mutes") {
  TestEnvironment env;
  const auto original = env.instrument;
  env.clipboard = ym2612::copy_operator(env.instrument, 0);
  env.clipboard.text = "different clipboard text";
  env.text = "31 20 19 15 14 127 3 15 7 115 ; external\r\n";
  env.selection.select_only(0);
  env.selection.extend(1);
  const auto source = ym2612::parse_operator_lines(env.text).front();
  env.paste();
  check_pasted(ym2612::operator_at(env.instrument, 0), source, true);
  check_pasted(ym2612::operator_at(env.instrument, 1), source, false);
  CHECK(ym2612::operator_at(env.instrument, 2) ==
        ym2612::operator_at(original, 2));
  CHECK(env.instrument.feedback == original.feedback);
  CHECK((env.steps() == Steps{"Paste to OP1, OP2"}));
  check_notice(megatoy::status::Severity::Success, "Pasted into OP1, OP2.");
}

TEST_CASE("four rows paste without a selection") {
  for (const int selected : {-1, 2}) {
    TestEnvironment env;
    if (selected >= 0) {
      env.selection.select_only(selected);
    }
    const auto original = env.instrument;
    env.text = ym2612::format_operator_lines(original, {3, 2, 1, 0});
    CHECK(env.can_paste());
    env.paste();
    for (int slot = 0; slot < 4; ++slot) {
      check_pasted(ym2612::operator_at(env.instrument, slot),
                   ym2612::operator_at(original, 3 - slot), slot % 2 == 0);
    }
    CHECK(env.instrument.feedback == original.feedback);
    CHECK((env.steps() == Steps{"Paste to OP1, OP2, OP3, OP4"}));
    check_notice(megatoy::status::Severity::Success,
                 "Pasted 4 operators into OP1, OP2, OP3, OP4.");
  }
}

TEST_CASE("partial rows follow selection order and ignore other text") {
  TestEnvironment env;
  const auto original = env.instrument;
  env.text =
      "@1\nmalformed row\n" + ym2612::format_operator_lines(original, {3, 0});
  env.selection.select_only(3);
  env.selection.extend(1);
  env.selection.extend(2);
  env.paste();
  check_pasted(ym2612::operator_at(env.instrument, 1),
               ym2612::operator_at(original, 3), false);
  check_pasted(ym2612::operator_at(env.instrument, 2),
               ym2612::operator_at(original, 0), true);
  CHECK(ym2612::operator_at(env.instrument, 3) ==
        ym2612::operator_at(original, 3));
  CHECK((env.steps() == Steps{"Paste to OP2, OP3"}));
}

TEST_CASE("text values are clamped before paste") {
  TestEnvironment env;
  env.selection.select_only(2);
  env.text = "-1 999 100 -8 99 999 99 -3 90 0\n";
  env.paste();
  const auto &op = ym2612::operator_at(env.instrument, 2);
  CHECK(op.attack_rate == 0);
  CHECK(op.decay_rate == 31);
  CHECK(op.sustain_rate == 31);
  CHECK(op.release_rate == 0);
  CHECK(op.sustain_level == 15);
  CHECK(op.total_level == 127);
  CHECK(op.key_scale == 3);
  CHECK(op.multiple == 0);
  CHECK(op.detune == 7);
  CHECK(!op.ssg_enable);
  CHECK(!op.amplitude_modulation_enable);
}

TEST_CASE("unavailable or invalid text uses the internal copy") {
  for (const std::string text :
       {"", "not MML", "1 2 3", "1 2 3 4 5 6 7 8 9 x"}) {
    TestEnvironment env;
    env.clipboard = ym2612::copy_operator(env.instrument, 2);
    env.text = text;
    env.selection.select_only(1);
    CHECK(env.can_paste());
    env.paste();
    check_pasted(ym2612::operator_at(env.instrument, 1), env.clipboard.op,
                 false);
  }
  TestEnvironment env;
  env.clipboard_available = false;
  env.clipboard = ym2612::copy_operator(env.instrument, 0);
  env.selection.select_only(3);
  env.paste();
  check_pasted(ym2612::operator_at(env.instrument, 3), env.clipboard.op, false);
}

TEST_CASE("failed paste leaves the patch and transaction alone") {
  TestEnvironment env;
  const auto original = env.instrument;
  env.selection.select_only(1);
  env.text = "malformed";
  env.paste();
  check_notice(megatoy::status::Severity::Warning, "Copy an operator first.");
  env.clipboard = ym2612::copy_operator(env.instrument, 0);
  env.selection.clear();
  env.paste();
  check_notice(megatoy::status::Severity::Warning,
               "Select an operator to paste into.");
  env.text = ym2612::format_operator_lines(original, {0});
  env.paste();
  CHECK(!env.can_paste());
  CHECK(env.instrument == original);
  CHECK(env.steps().empty());
}

TEST_CASE("swap is one transaction and preserves feedback and mutes") {
  TestEnvironment env;
  const auto original = env.instrument;
  for (const int count : {0, 1, 3, 4}) {
    env.selection.clear();
    for (int slot = 0; slot < count; ++slot) {
      env.selection.extend(slot);
    }
    env.swap();
    CHECK(env.instrument == original);
    CHECK(env.steps().empty());
  }
  env.selection.select_only(3);
  env.selection.extend(0);
  env.swap();
  check_pasted(ym2612::operator_at(env.instrument, 0),
               ym2612::operator_at(original, 3), true);
  check_pasted(ym2612::operator_at(env.instrument, 3),
               ym2612::operator_at(original, 0), false);
  CHECK(env.instrument.feedback == original.feedback);
  const auto changed = env.instrument;
  app::undo(env.context);
  CHECK(env.instrument == original);
  app::redo(env.context);
  CHECK(env.instrument == changed);
  CHECK((env.steps() == Steps{"Swap OP1 and OP4"}));
  env.swap();
  CHECK(env.instrument == original);
}

TEST_CASE("commands work on a document other than the active one") {
  TestEnvironment env;
  auto &session = env.services.patch_session;
  const auto active = env.document.id();
  const auto original = env.instrument;
  auto &other =
      *session.find_document(session.open_document(env.document.patch(), {}));
  const auto &instrument = other.patch().instrument;
  auto &selection = app::operator_edit(env.context, other).selection;
  CHECK(session.active_document_id() == active);
  selection.select_only(0);
  ui::copy_operators(env.context, other);
  CHECK(session.active_document_id() == active);
  selection.select_only(1);
  ui::paste_operators(env.context, other);
  CHECK(session.active_document_id() == other.id());
  check_pasted(ym2612::operator_at(instrument, 1), env.clipboard.op, false);
  CHECK(session.activate(active));
  selection.extend(2);
  app::swap_operators(env.context, other);
  CHECK(session.active_document_id() == other.id());
  check_pasted(ym2612::operator_at(instrument, 1),
               ym2612::operator_at(original, 2), false);
  check_pasted(ym2612::operator_at(instrument, 2), env.clipboard.op, true);
  CHECK((env.steps(other.id()) == Steps{"Paste to OP2", "Swap OP2 and OP3"}));
  CHECK(env.instrument == original);
  CHECK(env.selection.empty());
  CHECK(env.steps().empty());
}

TEST_CASE("an operator dropped on another is swapped or copied") {
  TestEnvironment env;
  const auto original = env.instrument;
  app::drop_operator(env.context, env.document, 3, env.document, 1,
                     /*copy=*/false);
  check_pasted(ym2612::operator_at(env.instrument, 1),
               ym2612::operator_at(original, 3), false);
  check_pasted(ym2612::operator_at(env.instrument, 3),
               ym2612::operator_at(original, 1), false);
  check_notice(megatoy::status::Severity::Success, "Swap OP2 and OP4.");
  app::drop_operator(env.context, env.document, 0, env.document, 2,
                     /*copy=*/true);
  check_pasted(ym2612::operator_at(env.instrument, 2),
               ym2612::operator_at(original, 0), true);
  check_notice(megatoy::status::Severity::Success, "Copied OP1 to OP3.");

  // From another patch it is copied whichever was asked for.
  ym2612::Patch patch;
  patch.name = "Bass";
  auto &session = env.services.patch_session;
  auto &other = *session.find_document(session.open_document(patch, {}));
  const auto changed = env.instrument;
  app::drop_operator(env.context, env.document, 0, other, 1, /*copy=*/false);
  CHECK(session.active_document_id() == other.id());
  check_pasted(ym2612::operator_at(other.patch().instrument, 1),
               ym2612::operator_at(changed, 0), true);
  app::drop_operator(env.context, other, 0, env.document, 0, /*copy=*/false);
  CHECK(session.active_document_id() == env.document.id());
  check_pasted(ym2612::operator_at(env.instrument, 0),
               ym2612::operator_at(patch.instrument, 0), true);
  check_notice(megatoy::status::Severity::Success,
               "Copied OP1 of Bass to OP1.");
  CHECK((env.steps() == Steps{"Swap OP2 and OP4", "Copy OP1 to OP3",
                              "Copy OP1 of Bass to OP1"}));
}

} // namespace
