#include "app/drop_actions.hpp"
#include "app/library_actions.hpp"
#include "gui/components/confirmation_dialog.hpp"
#include "gui/components/main_menu.hpp"
#include "gui/input/document_shortcuts.hpp"
#include "gui/input/history_shortcuts.hpp"
#include "gui/save_export_popups.hpp"
#include "gui/window_title.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/library_app.hpp"

#include <chrono>

namespace {

namespace fs = std::filesystem;
using namespace app;

/// Presses one of the buttons of the dialog about unsaved changes.
void reply(LibraryApp &app, const char *button) {
  AppUi window(app);
  press_in_dialog(button,
                  [&] { ui::render_confirmation_dialog(window.context); });
}

/// Runs the Save As that was asked for, as drawing the editor does.
void draw_save_as(LibraryApp &app) {
  const HeadlessImGui gui;
  ImGui::NewFrame();
  ui::SaveAsMenuPlace menu;
  ui::render_save_export_popups(app.session, app.state.save_as_state, menu);
  ImGui::EndFrame();
}

patches::DocumentId drop(LibraryApp &app, const fs::path &file) {
  handle_drop(app.context, file);
  return app.session.active_document_id();
}

TEST_CASE("closing asks where there are unsaved changes") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.add("patches/b.dmp", 2);
  app.add("patches/c.dmp", 4);
  const auto a = app.open("patches/a.dmp");
  const auto c = app.open("patches/c.dmp");
  const auto b = app.open("patches/b.dmp");
  app.edit(5);

  request_close_document(app.context, a);
  CHECK(app.question() == "");
  request_close_document(app.context, b);
  CHECK(app.question() == "Save changes to \"b\" before closing?\n[Save]");
  app.state.reveal_document.reset();
  reply(app, "Cancel");
  CHECK(app.state.reveal_document == b);
  app.expect(R"(
patches/a.dmp 1
patches/b.dmp 2
patches/c.dmp 4
open "c" 4 patches/c.dmp
active "b" 5 modified patches/b.dmp
)");

  request_close_document(app.context, b);
  reply(app, "Discard Changes");
  CHECK(app.state.reveal_document == c);
  request_close_document(app.context, c);
  request_close_document(app.context, app.session.active_document_id());
  CHECK(app.question() == "");
  app.expect(R"(
patches/a.dmp 1
patches/b.dmp 2
patches/c.dmp 4
active "Untitled" 3
)");
}

TEST_CASE("saving before a close keeps open what was not saved") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.add_bank("patches/bank.opm", {1, 2});
  add_patch(app.root / "disk/out.dmp", 1);
  const auto a = app.open("patches/a.dmp");
  app.edit(5);
  const auto out = drop(app, app.root / "disk/out.dmp");
  app.edit(6);
  const auto instrument = app.open("patches/bank.opm/1_v2");
  app.edit(7);

  request_close_document(app.context, a);
  reply(app, "Save");
  fs::remove_all(app.root / "disk");
  request_close_document(app.context, out);
  reply(app, "Save");
  CHECK(app.session.active_document_id() == out);
  // An instrument of a bank is saved as a file of its own.
  request_close_document(app.context, instrument);
  reply(app, "Save");
  draw_save_as(app);
  CHECK(fake_desktop.offered == app.folder / "v2.dmp");
  app.expect(R"(
patches/a.dmp 5
patches/bank.opm 1 2
open "out" 6 modified /disk/out.dmp
active "v2" 7 modified patches/bank.opm/1_v2
success: Saved patches/a.dmp
error: Failed to write disk/out.dmp
)");

  megatoy::status::clear();
  fake_desktop.choose(app.folder / "solo.dmp");
  request_close_document(app.context, instrument);
  reply(app, "Save");
  draw_save_as(app);
  app.expect(R"(
patches/a.dmp 5
patches/bank.opm 1 2
patches/solo.dmp 7
open "out" 6 modified /disk/out.dmp
active "solo" 7 patches/solo.dmp
success: Saved patches/solo.dmp
)");
}

TEST_CASE("a patch in a read only folder is saved elsewhere") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.add_workspace_folder(app.root / "other");
  set_read_only(app.services.preference_manager.workspace(), app.folder);
  app.repository.refresh();
  const auto a = app.open("patches/a.dmp");
  app.edit(5);
  fake_desktop.choose(app.root / "other/a.dmp");
  save_and_close_document(app.context, a);
  draw_save_as(app);
  app.expect(R"(
other/a.dmp 5
patches/a.dmp 1
active "a" 5 other/a.dmp
success: Saved other/a.dmp
)");
}

/// The question an exit asks; none when the app may close.
std::string ask_to_exit(LibraryApp &app) {
  app.state.exit_requested = false;
  app.state.confirmation_state = app::exit_confirmation(app.session);
  return app.question();
}

TEST_CASE("the app closes only once everything is saved") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  add_patch(app.root / "disk/out.dmp", 1);
  const auto a = app.open("patches/a.dmp");
  app.edit(5);
  drop(app, app.root / "disk/out.dmp");
  app.edit(6);

  CHECK(ask_to_exit(app) == "2 patches have unsaved changes. Do you want to "
                            "discard them and exit?");
  save_and_exit(app.context, a);
  CHECK(!app.state.exit_requested);

  fs::remove_all(app.root / "disk");
  CHECK(ask_to_exit(app) == "Save changes to \"out\" before exiting?\n[Save]");
  reply(app, "Save");
  CHECK(!app.state.exit_requested);
  app.expect(R"(
patches/a.dmp 5
open "a" 5 patches/a.dmp
active "out" 6 modified /disk/out.dmp
success: Saved patches/a.dmp
error: Failed to write disk/out.dmp
)");

  fs::create_directories(app.root / "disk");
  ask_to_exit(app);
  reply(app, "Save");
  CHECK(app.state.exit_requested);
  CHECK(app.session.modified_document_count() == 0);
}

TEST_CASE("the app stays open while an untitled patch has no file") {
  LibraryApp app;
  app.edit(5);
  const auto untitled = app.session.active_document_id();
  CHECK(ask_to_exit(app) ==
        "You have unsaved changes. Do you want to discard them and exit?");
  save_and_exit(app.context, untitled);
  CHECK(!app.state.exit_requested);
  app.expect("\npatches/\nactive \"Untitled\" 5 modified\n");

  fake_desktop.choose(app.folder / "new.dmp");
  save_and_exit(app.context, untitled);
  CHECK(app.state.exit_requested);

  app.edit(6);
  ask_to_exit(app);
  reply(app, "Discard Changes");
  CHECK(app.state.exit_requested);
  app.expect(R"(
patches/new.dmp 5
active "new" 6 patches/new.dmp
success: Saved patches/new.dmp
)");
}

TEST_CASE("shortcuts close what has the keyboard and open a patch") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  const HeadlessImGui gui;
  auto &io = ImGui::GetIO();
  io.ConfigInputTrickleEventQueue = false;
  const auto press = [&](ImGuiKey key, const std::string &window) {
    for (const bool down : {true, false}) {
      io.AddKeyEvent(ImGuiMod_Ctrl, down);
      io.AddKeyEvent(key, down);
      ImGui::NewFrame();
      ImGui::SetNextWindowFocus();
      ImGui::Begin(window.c_str());
      ImGui::End();
      ui::handle_close_shortcut(app.context);
      ui::handle_new_shortcut(app.context);
      ImGui::EndFrame();
    }
  };
  auto &prefs = app.state.prefs;
  prefs.show_patch_lab = prefs.show_midi_keyboard = prefs.show_waveform = true;
  press(ImGuiKey_W, ui::panel_window_id(ui::PATCH_LAB_TITLE));
  CHECK(!prefs.show_patch_lab);
  CHECK(prefs.show_midi_keyboard);
  press(ImGuiKey_W, ui::panel_window_id(ui::SOFT_KEYBOARD_TITLE));
  CHECK(!prefs.show_midi_keyboard);
  CHECK(prefs.show_waveform);
  press(ImGuiKey_W, ui::panel_window_id(ui::WAVEFORM_TITLE));
  CHECK(!prefs.show_waveform);

  const auto a = app.open("patches/a.dmp");
  press(ImGuiKey_N, "Preferences");
  press(ImGuiKey_W, "Preferences");
  app.expect(R"(
patches/a.dmp 1
open "a" 1 patches/a.dmp
active "Untitled" 3
)");
  press(ImGuiKey_W, ui::panel_window_id(ui::LIBRARY_ID));
  CHECK(app.session.active_document_id() == a);
  app.edit(5);
  press(ImGuiKey_W, ui::patch_editor_window_title("a", 1));
  CHECK(app.question() == "Save changes to \"a\" before closing?\n[Save]");
}

TEST_CASE("no shortcut acts behind a dialog") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.open("patches/a.dmp");
  app.edit(5);
  AppUi window(app);
  const HeadlessImGui gui;
  auto &io = ImGui::GetIO();
  io.ConfigInputTrickleEventQueue = false;
  const auto press = [&](ImGuiKey key) {
    for (const bool down : {true, false}) {
      io.AddKeyEvent(ImGuiMod_Ctrl, down);
      io.AddKeyEvent(key, down);
      ImGui::NewFrame();
      ui::render_confirmation_dialog(window.context);
      ui::render_main_menu(window.context);
      ui::handle_history_shortcuts(app.context);
      ui::handle_new_shortcut(app.context);
      ImGui::EndFrame();
    }
  };
  const auto before = app.text();
  app.state.danger_confirmation = {"Delete Patch?", "", "Delete", [] {}};
  press(ImGuiKey_None);
  for (const auto key : {ImGuiKey_S, ImGuiKey_Z, ImGuiKey_N}) {
    press(key);
    CHECK(app.text() == before);
  }
  press(ImGuiKey_Escape);
  CHECK(app.question() == "");
  press(ImGuiKey_Z);
  CHECK(app.text() != before);
}

TEST_CASE("open documents follow what changes outside") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.add("patches/b.dmp", 2);
  add_patch(app.root / "disk/out.dmp", 1);
  app.session.pin(drop(app, app.root / "disk/out.dmp"));
  const auto a = app.open("patches/a.dmp");
  const auto b = app.open("patches/b.dmp");
  app.edit(5);
  auto later = fs::last_write_time(app.folder) + std::chrono::hours(1);
  const auto write = [&](const char *path, int algorithm) {
    add_patch(app.root / path, algorithm);
    fs::last_write_time(app.root / path, later);
  };

  write("disk/out.dmp", 4);
  follow_outside_changes(app.context, /*check_outside_files=*/true);
  write("patches/a.dmp", 6);
  write("patches/b.dmp", 7);
  app.add("patches/new.dmp", 0);
  fs::last_write_time(app.folder, later);
  follow_outside_changes(app.context, /*check_outside_files=*/false);
  const auto on_disk = [&](patches::DocumentId id) {
    const auto &version = app.session.find_document(id)->disk_version();
    return version ? version->instrument.algorithm : -1;
  };
  CHECK(on_disk(b) == 7);
  CHECK(on_disk(a) == -1);
  app.expect(R"(
disk/out.dmp 4
patches/a.dmp 6
patches/b.dmp 7
patches/new.dmp 0
open "out" 4 /disk/out.dmp
open "a" 6 patches/a.dmp
active "b" 5 modified patches/b.dmp
)");
  app::activate_document(app.context, a);
  app::undo(app.context);
  CHECK(app.session.current_patch().instrument.algorithm == 1);

  // The choice lasts until the edit is undone, or saved over the file.
  const auto write_again = [&](int algorithm) {
    later += std::chrono::hours(1);
    write("patches/b.dmp", algorithm);
    fs::last_write_time(app.folder, later);
    follow_outside_changes(app.context, /*check_outside_files=*/false);
  };
  app::activate_document(app.context, b);
  app::undo(app.context);
  CHECK(on_disk(b) == 7);
  write_again(6);
  CHECK(app.session.current_patch().instrument.algorithm == 6);
  CHECK(on_disk(b) == -1);
  app.edit(5);
  write_again(3);
  CHECK(on_disk(b) == 3);
  CHECK(app.session.save_current_patch().is_success());
  CHECK(on_disk(b) == -1);
  app.edit(4);
  write_again(3);
  CHECK(on_disk(b) == 3);
  write_again(5);
  CHECK(on_disk(b) == -1);
}

TEST_CASE("a duplicate written over an open patch shows in its editor") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.add("patches/bass.dmp", 1);
  app.open("patches/bass.dmp");
  const auto duplicate_over_bass = [&app] {
    // Apart from the time the editor read the file at.
    fs::last_write_time(app.folder / "bass.dmp",
                        fs::file_time_type::clock::now() -
                            std::chrono::hours(1));
    follow_outside_changes(app.context, /*check_outside_files=*/false);
    fake_desktop.choose(app.folder / "bass.dmp");
    request_patch_duplicate(app.context, app.entry("patches/lead.dmp"));
    follow_outside_changes(app.context, /*check_outside_files=*/false);
  };

  duplicate_over_bass();
  app.expect(R"(
patches/bass.dmp 4
patches/lead.dmp 4
active "bass" 4 patches/bass.dmp
success: Saved patches/bass.dmp
)");

  app.edit(5);
  app.add("patches/lead.dmp", 6);
  duplicate_over_bass();
  const auto &document = app.session.active_document();
  CHECK(document.is_modified());
  CHECK(document.disk_version()->instrument.algorithm == 6);
}

TEST_CASE("undoing an edit leaves the patch the file it has now") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.open("patches/lead.dmp");
  app.edit(5);
  request_patch_rename(app.context, app.entry("patches/lead.dmp"));
  app.answer("solo");
  CHECK(app.session.save_current_patch().is_success());
  megatoy::status::clear();
  const std::string saved = R"(
patches/solo.dmp 5
active "solo" 5 patches/solo.dmp
)";
  app.expect(saved);
  app::undo(app.context);
  app.expect(R"(
patches/solo.dmp 5
active "solo" 4 modified patches/solo.dmp
)");
  app::redo(app.context);
  app.expect(saved);

  // A step that parted the two brings them together again.
  app::begin_change(app.context, "Random", {});
  app.session.show_untitled(app.session.current_patch());
  app::commit_change(app.context);
  app.expect("\npatches/solo.dmp 5\nactive \"Untitled\" 5 modified\n");
  app::undo(app.context);
  app.expect(saved);
}

TEST_CASE(
    "undoing a new sound brings back the name of a patch without a file") {
  LibraryApp app;
  app.add("patches/kick.dmp", 4);
  app.open("patches/kick.dmp");
  fake_desktop.trash = FakeDesktop::Trash::Missing;
  request_patch_deletion(app.context, app.entry("patches/kick.dmp"));
  app.confirm();
  megatoy::status::clear();
  const std::string deleted = app.text();

  app::begin_change(app.context, "Random", {});
  app.session.show_untitled(make_patch(6));
  app::commit_change(app.context);
  const std::string random = app.text();
  app::undo(app.context);
  app.expect(deleted);
  app::redo(app.context);
  app.expect(random);
}

TEST_CASE("undo gives the patch back its file where that is now") {
  LibraryApp app;
  app.add("patches/pads/lead.dmp", 4);
  app.add("patches/pads/pack.ginpkg", 3);
  app.add_bank("patches/pads/bank.opm", {1, 2}, /*named=*/false);
  const auto detach = [&](const std::string &path) {
    app.open(path);
    app::begin_change(app.context, "Random", {});
    app.session.show_untitled(make_patch(6));
    app::commit_change(app.context);
  };
  const auto shown = [&] {
    const auto &document = app.session.active_document();
    return patches::document_label(document) + " in " +
           app.repository.path_of(document.source()) +
           (document.is_modified() ? " modified" : "");
  };
  const auto rename = [&](const std::string &path, const std::string &name) {
    request_patch_rename(app.context, app.entry(path));
    app.answer(name);
  };

  detach("patches/pads/lead.dmp");
  rename("patches/pads/lead.dmp", "solo");
  app::undo(app.context);
  CHECK(shown() == "solo in patches/pads/solo.dmp");
  app::redo(app.context);
  CHECK(shown() == "Untitled in  modified");

  // A document further back in the tabs follows too, and so does what a
  // redo brings back.
  detach("patches/pads/pack.ginpkg/latest");
  rename("patches/pads/pack.ginpkg", "crate");
  rename("patches/pads", "shelf");
  app::undo(app.context);
  CHECK(shown() == "crate in patches/shelf/crate.ginpkg/latest");
  app::undo(app.context, app.session.documents().front()->id());
  CHECK(shown() == "solo in patches/shelf/solo.dmp");

  detach("patches/shelf/bank.opm/1_bank_1");
  rename("patches/shelf/bank.opm", "kit");
  request_patch_move(app.context, app.entry("patches/shelf/kit.opm"),
                     app.entry("patches"));
  app::undo(app.context);
  CHECK(shown() == "kit_1 in patches/kit.opm/1_kit_1");
  app.press("Undo");
  CHECK(shown() == "kit_1 in patches/shelf/kit.opm/1_kit_1");
}

TEST_CASE("a patch counts as unsaved while its file is gone") {
  LibraryApp app;
  app.add("patches/a.dmp", 1);
  app.add("patches/b.dmp", 2);
  add_patch(app.root / "disk/out.dmp", 4);
  app.session.pin(drop(app, app.root / "disk/out.dmp"));
  const auto a = app.open("patches/a.dmp");
  app.open("patches/b.dmp");
  auto later = fs::last_write_time(app.folder);
  const auto follow = [&] {
    later += std::chrono::hours(1);
    fs::last_write_time(app.folder, later);
    follow_outside_changes(app.context, /*check_outside_files=*/true);
  };

  fs::remove(app.root / "disk/out.dmp");
  CHECK(app.session.outside_file_changed());
  fs::rename(app.folder / "a.dmp", app.root / "a.dmp");
  fs::remove(app.folder / "b.dmp");
  follow();
  CHECK(!app.session.outside_file_changed());
  app.expect(R"(
a.dmp 1
disk/
patches/
open "out" 4 modified /disk/out.dmp
open "a" 1 modified patches/a.dmp
active "b" 2 modified patches/b.dmp
)");
  CHECK(ask_to_exit(app) == "3 patches have unsaved changes. Do you want to "
                            "discard them and exit?");
  app.state.confirmation_state = {};
  request_close_document(app.context, a);
  CHECK(app.question() == "Save changes to \"a\" before closing?\n[Save]");
  app.state.confirmation_state = {};

  // Back as it was, written again by a save, and back with other contents.
  fs::rename(app.root / "a.dmp", app.folder / "a.dmp");
  CHECK(app.session.save_current_patch().is_success());
  add_patch(app.root / "disk/out.dmp", 6);
  fs::last_write_time(app.root / "disk/out.dmp", later);
  follow();
  app.expect(R"(
disk/out.dmp 6
patches/a.dmp 1
patches/b.dmp 2
open "out" 6 /disk/out.dmp
open "a" 1 patches/a.dmp
active "b" 2 patches/b.dmp
)");
}

} // namespace
