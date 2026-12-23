// The rows of the File, Edit and View menus, chosen some time after they were
// made, as the system's menu bar does.

#include "app/library_actions.hpp"
#include "app/operator_commands.hpp"
#include "gui/components/main_menu.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/library_app.hpp"

#include <string>

namespace {

struct Menus {
  LibraryApp app;
  HeadlessImGui gui;
  AppUi window{app};

  Menus() {
    app.add("patches/lead.dmp", 4);
    app.add("patches/bass.dmp", 1);
    app.open("patches/lead.dmp");
  }

  /// The rows of all three, those of submenus too.
  ui::MenuRows rows() {
    ui::MenuRows all;
    for (const auto &menu : ui::kMainMenus) {
      ui::append(all, menu.rows(window.context));
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
      ui::append(all, ui::MenuRows(all[i].rows));
    }
    return all;
  }

  ui::MenuRow row(const std::string &label) {
    for (const auto &row : rows()) {
      if (row.label == label) {
        return row;
      }
    }
    CHECK(label == "a row's label");
    return {};
  }

  void select_operators() {
    auto &document = app.session.active_document();
    app::operator_edit(app.context, document).selection.select_only(0);
    app::operator_edit(app.context, document).selection.extend(1);
  }
};

void check_actions(const ui::MenuRows &rows) {
  for (const auto &row : rows) {
    DOCTEST_INFO(row.label);
    if (row.separator || row.submenu) {
      CHECK(!row.action);
    } else if (row.enabled) {
      CHECK(!row.label.empty());
      CHECK(row.action);
    }
  }
}

TEST_CASE("every row that can be chosen does something") {
  Menus menus;
  check_actions(menus.rows());
  menus.app.edit(5);
  menus.select_operators();
  check_actions(menus.rows());
  CHECK(menus.row("Undo Algorithm").enabled);
  CHECK(menus.row("Swap OP1 and OP2").enabled);
  CHECK(menus.row("Remove Folder").rows.size() == 1);
}

TEST_CASE("a disabled row does nothing when chosen all the same") {
  Menus menus;
  const auto before = menus.app.text();
  int disabled = 0;
  for (const auto &row : menus.rows()) {
    if (!row.enabled && row.action) {
      ++disabled;
      row.action();
    }
  }
  // Save, Undo, Redo and the operators' three.
  CHECK(disabled == 6);
  CHECK(!menus.app.state.save_as_state.requested);
  CHECK(menus.app.text() == before);
}

TEST_CASE("a row acts on what is there by the time it is chosen") {
  Menus menus;
  auto &app = menus.app;
  const auto before = app.text();
  app.edit(5);
  const auto undo = menus.row("Undo Algorithm").action;
  undo();
  CHECK(app.text() == before);
  undo();
  CHECK(app.text() == before);
  menus.row("Redo Algorithm").action();
  undo();
  CHECK(app.text() == before);

  // The operators' rows keep to the document they were made for.
  auto patch = make_patch(2);
  patch.instrument.operators[0].total_level = 20;
  CHECK(formats::write_patch(patch, app.root / "patches" / "swap.dmp"));
  app.repository.refresh();
  app.open("patches/swap.dmp");
  menus.select_operators();
  const auto swap = menus.row("Swap OP1 and OP2").action;
  const auto swapped = app.session.active_document_id();
  app.open("patches/bass.dmp");
  const auto close = menus.row("Close Patch").action;
  const auto bass = app.session.active_document_id();
  swap();
  CHECK(app.session.find_document(swapped)->is_modified());
  CHECK(!app.session.find_document(bass)->is_modified());

  close();
  const auto closed = app.text();
  CHECK(app.session.find_document(bass) == nullptr);
  close();
  CHECK(app.text() == closed);
  app::undo(app.context);
  app::close_document(app.context, swapped);
  const auto without = app.text();
  swap();
  CHECK(app.text() == without);

  const auto remove = menus.row(app.folder.string()).action;
  remove();
  CHECK(app.repository.tree().empty());
  const auto removed = app.text();
  remove();
  CHECK(app.text() == removed);
}

} // namespace
