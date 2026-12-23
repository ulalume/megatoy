#include "app/library_actions.hpp"
#include "app/library_undo.hpp"
#include "gui/components/confirmation_dialog.hpp"
#include "gui/patch_save_dialog.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"
#include "support/library_app.hpp"

#include <chrono>
#include <thread>

namespace {

namespace fs = std::filesystem;
using namespace app;

TEST_CASE("a renamed patch keeps its rating and unsaved changes") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.add("patches/taken.dmp", 1);
  app.rate("patches/lead.dmp", 3);
  app.open("patches/lead.dmp");
  app.edit(5);
  const auto before = app.text();

  request_patch_rename(app.context, app.entry("patches/lead.dmp"));
  CHECK(app.question() == "Rename Patch\nFilename: lead\n[Rename]");
  CHECK(app.refusal("") == "Filename cannot be empty.");
  CHECK(app.refusal("a/b") == "Name contains invalid characters.");
  CHECK(app.refusal("taken") == "A file with that name already exists.");
  CHECK(app.refusal("lead") == "");
  app.answer("solo");
  app.expect(R"(
patches/.ym2612/solo.dmp.json rated 3
patches/solo.dmp 4
patches/taken.dmp 1
active "solo" 5 modified patches/solo.dmp
success: Renamed to "solo". [Undo]
)");
  app.check_undo(before, "success: Renamed to \"lead\".");
}

TEST_CASE("a renamed folder takes what is open in it along") {
  LibraryApp app;
  app.add_pads();
  app.add("patches/taken/x.dmp", 0);
  const auto before = app.text();

  request_patch_rename(app.context, app.entry("patches/pads"));
  CHECK(app.question() == "Rename Folder\nFolder name: pads\n[Rename]");
  CHECK(app.refusal("") == "Folder name cannot be empty.");
  CHECK(app.refusal("taken") == "A folder with that name already exists.");
  app.answer("soft.pads");
  app.expect(R"(
patches/soft.pads/.ym2612/warm.dmp.json rated 2
patches/soft.pads/bank.opm 1 2
patches/soft.pads/pack.ginpkg 5 6
patches/soft.pads/warm.dmp 4
patches/taken/x.dmp 0
open "pack" 6 patches/soft.pads/pack.ginpkg/latest
active "warm" 7 modified patches/soft.pads/warm.dmp
success: Renamed to "soft.pads". [Undo]
)");
  app.check_undo(before, "success: Renamed to \"pads\".");
}

TEST_CASE("a bank and a package are renamed as files") {
  LibraryApp app;
  app.add_pads();
  const auto before = app.text();
  request_patch_rename(app.context, app.entry("patches/pads/pack.ginpkg"));
  CHECK(app.question() == "Rename Patch\nFilename: pack\n[Rename]");
  app.answer("kick");
  app.expect(R"(
patches/pads/.ym2612/warm.dmp.json rated 2
patches/pads/bank.opm 1 2
patches/pads/kick.ginpkg 5 6
patches/pads/warm.dmp 4
open "kick" 6 patches/pads/kick.ginpkg/latest
active "warm" 7 modified patches/pads/warm.dmp
success: Renamed to "kick". [Undo]
)");
  app.check_undo(before, "success: Renamed to \"pack\".");

  app.open("patches/pads/bank.opm/1_v2");
  request_patch_rename(app.context, app.entry("patches/pads/bank.opm"));
  CHECK(app.question() == "Rename Patch\nFilename: bank\n[Rename]");
  app.answer("crate");
  CHECK(app.session.repository().path_of(
            app.session.active_document().source()) ==
        "patches/pads/crate.opm/1_v2");
  app.press("Undo");
  CHECK(app.session.repository().path_of(
            app.session.active_document().source()) ==
        "patches/pads/bank.opm/1_v2");
}

TEST_CASE("the workspace follows its folder when that is renamed") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.open("patches/lead.dmp");
  const auto before = app.text();

  request_patch_rename(app.context, app.entry("patches"));
  app.answer("tunes");
  app.expect(R"(
tunes/lead.dmp 4
active "lead" 4 tunes/lead.dmp
success: Renamed to "tunes". [Undo]
)");
  const auto &workspace = app.services.preference_manager.workspace();
  CHECK(workspace.paths() == std::vector<fs::path>{app.root / "tunes"});
  app.check_undo(before, "success: Renamed to \"patches\".");
}

TEST_CASE("moves are undone and refused where the name is taken") {
  LibraryApp app;
  app.add_pads();
  app.open("patches/pads/bank.opm/1_v2");
  app.add("patches/deep/pads/x.dmp", 0);
  app.add("patches/shelf/warm.dmp", 1);
  const auto before = app.text();
  const auto move = [&app](const std::string &path, const std::string &to) {
    request_patch_move(app.context, app.entry(path), app.entry(to));
  };

  move("patches/pads/warm.dmp", "patches");
  app.expect(R"(
patches/.ym2612/warm.dmp.json rated 2
patches/deep/pads/x.dmp 0
patches/pads/bank.opm 1 2
patches/pads/pack.ginpkg 5 6
patches/shelf/warm.dmp 1
patches/warm.dmp 4
open "pack" 6 patches/pads/pack.ginpkg/latest
open "warm" 7 modified patches/warm.dmp
active "v2" 2 patches/pads/bank.opm/1_v2
success: Moved "warm" to "patches". [Undo]
)");
  app.check_undo(before, "success: Moved \"warm\" to \"pads\".");

  megatoy::status::clear();
  move("patches/pads", "patches/shelf");
  app.expect(R"(
patches/deep/pads/x.dmp 0
patches/shelf/pads/.ym2612/warm.dmp.json rated 2
patches/shelf/pads/bank.opm 1 2
patches/shelf/pads/pack.ginpkg 5 6
patches/shelf/pads/warm.dmp 4
patches/shelf/warm.dmp 1
open "pack" 6 patches/shelf/pads/pack.ginpkg/latest
open "warm" 7 modified patches/shelf/pads/warm.dmp
active "v2" 2 patches/shelf/pads/bank.opm/1_v2
success: Moved "pads" to "shelf". [Undo]
)");
  app.check_undo(before, "success: Moved \"pads\" to \"patches\".");

  megatoy::status::clear();
  move("patches/pads/warm.dmp", "patches/shelf");
  move("patches/pads", "patches/deep");
  move("patches", "patches/shelf");
  app.expect(before + R"(error: "shelf" already has "warm".
error: "deep" already has "pads".
error: Could not move "patches".
)");
}

TEST_CASE("copies take a free name and are taken away again") {
  LibraryApp app;
  app.add_pads();
  const auto before = app.text();
  const auto copy = [&app](const std::string &path, const std::string &to) {
    request_patch_copy(app.context, app.entry(path), app.entry(to));
  };

  copy("patches/pads/warm.dmp", "patches/pads");
  app.open("patches/pads/warm copy.dmp");
  app.expect(R"(
patches/pads/.ym2612/warm copy.dmp.json rated 2
patches/pads/.ym2612/warm.dmp.json rated 2
patches/pads/bank.opm 1 2
patches/pads/pack.ginpkg 5 6
patches/pads/warm copy.dmp 4
patches/pads/warm.dmp 4
open "pack" 6 patches/pads/pack.ginpkg/latest
open "warm" 7 modified patches/pads/warm.dmp
active "warm copy" 4 patches/pads/warm copy.dmp
success: Copied "warm" to "pads". [Undo]
)");
  app.press("Undo");
  app.expect(R"(
patches/pads/.ym2612/warm.dmp.json rated 2
patches/pads/bank.opm 1 2
patches/pads/pack.ginpkg 5 6
patches/pads/warm.dmp 4
open "pack" 6 patches/pads/pack.ginpkg/latest
open "warm" 7 modified patches/pads/warm.dmp
active "warm copy" 4
success: Removed the copy.
)");
}

TEST_CASE("what is copied out of a bank or a folder stands on its own") {
  LibraryApp app;
  app.add_pads();
  const auto pads = app.entry("patches/pads");
  const auto root = app.entry("patches");

  request_patch_copy(app.context, app.entry("patches/pads/bank.opm/1_v2"),
                     root);
  CHECK(app.toast() == "Copied \"v2\" to \"patches\".");
  megatoy::status::clear();
  const auto before = app.text();
  request_patch_copy(app.context, pads, root);
  app.expect(R"(
patches/pads copy/.ym2612/warm.dmp.json rated 2
patches/pads copy/bank.opm 1 2
patches/pads copy/pack.ginpkg 5 6
patches/pads copy/warm.dmp 4
patches/pads/.ym2612/warm.dmp.json rated 2
patches/pads/bank.opm 1 2
patches/pads/pack.ginpkg 5 6
patches/pads/warm.dmp 4
patches/v2.dmp 2
open "pack" 6 patches/pads/pack.ginpkg/latest
active "warm" 7 modified patches/pads/warm.dmp
success: Copied "pads" to "patches". [Undo]
)");
  app.check_undo(before, "success: Removed the copy.");

  megatoy::status::clear();
  request_patch_copy(app.context, pads, pads);
  app.expect(before + "error: Could not copy \"pads\".\n");
}

TEST_CASE("only patches are copied in from outside") {
  LibraryApp app;
  add_patch(app.root / "disk/a.dmp", 1);
  add_patch(app.root / "disk/more/b.dmp", 2);
  write_text(app.root / "disk/more/notes.txt", "notes");
  write_text(app.root / "disk/notes.txt", "notes");
  const auto before = app.text();
  const auto copy = [&app](const std::vector<fs::path> &files) {
    megatoy::status::clear();
    request_files_copy(app.context, files, app.entry("patches"));
  };
  const auto disk = app.root / "disk";

  copy({disk / "a.dmp", disk / "more", disk / "notes.txt"});
  app.expect(R"(
disk/a.dmp 1
disk/more/b.dmp 2
disk/more/notes.txt notes
disk/notes.txt notes
patches/a.dmp 1
patches/more/b.dmp 2
active "Untitled" 3
success: Copied 2 items to "patches". 1 item holds no patch megatoy reads. [Undo]
)");
  app.check_undo(before, "success: Removed the copies.");

  copy({disk / "notes.txt", disk / "missing.dmp", disk / "a.dmp"});
  CHECK(app.toast() ==
        "Copied \"a.dmp\" to \"patches\". 2 items hold no patch megatoy "
        "reads.");
  app.check_undo(before, "success: Removed the copy.");

  copy({disk / "notes.txt"});
  app.expect(before + "warning: Nothing in \"notes.txt\" is a patch "
                      "megatoy reads, so nothing was copied.\n");
  copy({disk / "notes.txt", disk / "missing.dmp"});
  app.expect(before + "warning: Nothing in these items is a patch "
                      "megatoy reads, so nothing was copied.\n");
}

TEST_CASE("a new patch opens and a new folder leaves the editor alone") {
  LibraryApp app;
  app.add("patches/New folder/lead.dmp", 4);
  app.open("patches/New folder/lead.dmp");
  app.edit(5);

  request_new_patch(app.context, app.folder);
  const auto &prompt = app.state.new_patch_prompt;
  CHECK(prompt.has_value());
  CHECK(prompt->folder == app.folder);
  CHECK(prompt->extension == ".dmp");
  CHECK(prompt->formats.size() == app.session.save_formats().size());
  prompt->on_confirm("bass", ".tfi");
  CHECK(app.state.reveal_document == app.session.active_document_id());
  prompt->on_confirm("bass", ".tfi");

  request_new_folder(app.context, app.folder);
  CHECK(app.question() == "New Folder\nFolder name: New folder 2\n[Create]");
  CHECK(app.refusal("") == "Folder name cannot be empty.");
  CHECK(app.refusal("a/b") == "Folder name contains invalid characters.");
  CHECK(app.refusal("New folder") == "\"New folder\" already exists.");
  const auto create = app.state.text_prompt->on_confirm;
  app.answer("drums");
  create("drums");
  app.expect(R"(
patches/New folder/lead.dmp 4
patches/bass.tfi 3
patches/drums/
open "lead" 5 modified patches/New folder/lead.dmp
active "bass" 3 patches/bass.tfi
success: Created "bass.tfi".
error: A patch with that name already exists.
success: Created "drums".
error: "drums" already exists.
)");
}

TEST_CASE("a name can be typed as soon as its prompt opens") {
  LibraryApp app;
  const HeadlessImGui gui;
  AppUi window(app);
  const auto type = [&window](const char *text) {
    for (int frame = 0; frame < 6; ++frame) {
      if (frame == 3) {
        ImGui::GetIO().AddInputCharactersUTF8(text);
      }
      ImGui::NewFrame();
      ui::render_confirmation_dialog(window.context);
      ImGui::EndFrame();
    }
  };
  request_new_folder(app.context, app.folder);
  type("drums");
  CHECK(app.state.text_prompt->text == "drums");
  // Over the name it opens with, also where that is the text left last time.
  app.state.text_prompt.reset();
  type("");
  request_new_folder(app.context, app.folder);
  app.state.text_prompt->text = "drums";
  type("bells");
  CHECK(app.state.text_prompt->text == "bells");
  app.state.text_prompt.reset();
  request_new_patch(app.context, app.folder);
  type("bass");
  CHECK(app.state.new_patch_prompt->name == "bass");
}

TEST_CASE("a copy named in the app's own dialog is written and opened") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  auto &duplicate = app.state.patch_duplicate_state;
  const auto copy = [&](int algorithm, const char *button) {
    duplicate.patch = make_patch(algorithm);
    duplicate.dialog = {"lead copy", ".dmp", app.folder};
    press_in_dialog(button,
                    [&] { ui::render_patch_duplicate_dialog(app.context); });
    CHECK(!duplicate.dialog.has_value());
  };
  const auto before = app.text();
  copy(5, "Cancel");
  app.expect(before);
  copy(5, "Duplicate");
  CHECK(app.session.current_patch().instrument.algorithm == 5);
  app::close_document(app.context, app.session.active_document_id());
  copy(6, "Overwrite");
  app.expect(R"(
patches/lead copy.dmp 6
patches/lead.dmp 4
active "lead copy" 6 patches/lead copy.dmp
success: Saved patches/lead copy.dmp
success: Saved patches/lead copy.dmp
)");
}

TEST_CASE("a read only folder is not asked about") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  const auto lead = app.entry("patches/lead.dmp");
  set_read_only(app.services.preference_manager.workspace(), app.folder);
  app.repository.refresh();
  request_new_patch(app.context, app.folder);
  CHECK(!app.state.new_patch_prompt.has_value());
  request_new_folder(app.context, app.folder);
  CHECK(app.question() == "");
}

TEST_CASE("a name taken or a file gone in the meantime is reported") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  request_patch_rename(app.context, app.entry("patches/lead.dmp"));
  app.answer("solo");
  app.add("patches/lead.dmp", 1);
  app.press("Undo");
  request_patch_rename(app.context, app.entry("patches/lead.dmp"));
  fs::remove(app.folder / "lead.dmp");
  app.answer("bass");
  fake_desktop.trash = FakeDesktop::Trash::Missing;
  request_patch_deletion(app.context, app.entry("patches/solo.dmp"));
  fs::remove(app.folder / "solo.dmp");
  app.confirm();
  app.repository.refresh();
  app.expect(R"(
patches/
active "Untitled" 3
error: Could not rename "solo".
error: Could not rename "lead".
error: Could not delete "solo".
)");
}

TEST_CASE("undo says so once its folder has left the workspace") {
  LibraryApp app;
  const auto other = app.root / "other";
  app.add_workspace_folder(other);
  app.add("other/a.dmp", 1);
  app.add("other/pads/b.dmp", 2);
  app.open("other/a.dmp");
  app.edit(5);
  const auto check_undo_fails = [&](const std::string &message) {
    request_workspace_folder_removal(app.context, other);
    CHECK(app.services.preference_manager.workspace().paths() ==
          std::vector<fs::path>{app.folder});
    const auto offered = app.text();
    app.press("Undo");
    app.expect(offered.substr(0, offered.rfind("success: ")) +
               "error: " + message + "\n");
    megatoy::status::clear();
    app.add_workspace_folder(other);
  };

  request_patch_rename(app.context, app.entry("other/a.dmp"));
  app.answer("c");
  check_undo_fails("Could not undo the rename.");
  request_patch_move(app.context, app.entry("other/c.dmp"),
                     app.entry("other/pads"));
  check_undo_fails("Could not undo the move.");
  request_patch_copy(app.context, app.entry("other/pads/b.dmp"),
                     app.entry("other"));
  check_undo_fails("Could not remove every copy.");
  request_patch_deletion(app.context, app.entry("other/pads"));
  app.confirm();
  check_undo_fails("Could not restore \"pads\".");
}

TEST_CASE("undo is withdrawn once what it would undo is written outside") {
  LibraryApp app;
  app.add("patches/pads/lead.dmp", 4);
  const auto touch = [](const fs::path &path) {
    fs::last_write_time(path,
                        fs::last_write_time(path) + std::chrono::hours(1));
  };
  const auto offered = [&app] {
    check_undo_offer(app.session);
    return !megatoy::status::entries().empty();
  };

  request_patch_rename(app.context, app.entry("patches/pads/lead.dmp"));
  app.answer("solo");
  CHECK(offered());

  request_patch_rename(app.context, app.entry("patches/pads/solo.dmp"));
  app.answer("lead");
  touch(app.folder / "pads/lead.dmp");
  CHECK(!offered());

  request_patch_rename(app.context, app.entry("patches/pads"));
  app.answer("keys");
  touch(app.folder / "keys");
  CHECK(!offered());

  request_patch_deletion(app.context, app.entry("patches/keys"));
  app.confirm();
  fs::create_directories(app.folder / "keys");
  CHECK(!offered());
}

TEST_CASE("undo is withdrawn once what it would undo is edited") {
  LibraryApp app;
  app.add("patches/pads/lead.dmp", 4);
  app.add("patches/pads/bass.dmp", 4);
  const auto lead = app.open("patches/pads/lead.dmp");
  app.edit(5);
  request_patch_rename(app.context, app.entry("patches/pads"));
  app.answer("keys");
  // The open documents are compared at most every 250 ms.
  const auto offered_later = [&app] {
    std::this_thread::sleep_for(std::chrono::milliseconds(260));
    check_undo_offer(app.session);
    return !megatoy::status::entries().empty();
  };

  check_undo_offer(app.session);
  app.open("patches/keys/bass.dmp");
  CHECK(offered_later());
  app::activate_document(app.context, lead);
  app.edit(6);
  CHECK(!offered_later());
}

} // namespace
