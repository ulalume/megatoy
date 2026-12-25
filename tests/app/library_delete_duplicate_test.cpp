#include "app/library_actions.hpp"
#include "platform/file_manager.hpp"
#include "support/library_app.hpp"

namespace {

using namespace app;
using Trash = FakeDesktop::Trash;

constexpr const char *kPadsDetached = R"(open "pack" 6
active "warm" 7 modified
)";

TEST_CASE("a folder goes to the trash and comes back") {
  LibraryApp app;
  app.add_pads();
  write_text(app.folder / "pads/notes.txt", "notes");
  const auto before = app.text();

  request_patch_deletion(app.context, app.entry("patches/pads"));
  CHECK(app.question() ==
        "Move to Bin?\n"
        "Move \"pads\" to the Bin?\n"
        "\n"
        "This moves the folder and the 5 patches in it to the Bin.\n"
        "\n"
        "It also holds 1 file the Library does not show, which go with it.\n"
        "[Move to Bin]");
  app.expect(before);
  app.confirm();
  app.expect(R"(
bin/pads/.ym2612/warm.dmp.json rated 2
bin/pads/bank.opm 1 2
bin/pads/notes.txt notes
bin/pads/pack.ginpkg 5 6
bin/pads/warm.dmp 4
patches/
)" + std::string(kPadsDetached) +
             "success: Moved \"pads\" to the Bin. [Undo]\n");
  app.check_undo(before, "success: Restored \"pads\".");
}

TEST_CASE("without a trash a folder is deleted and still comes back") {
  LibraryApp app;
  fake_desktop.trash = Trash::Missing;
  app.add_pads();
  const auto before = app.text();

  request_patch_deletion(app.context, app.entry("patches/pads"));
  CHECK(app.question() ==
        "Delete Folder?\n"
        "Delete \"pads\"?\n"
        "\n"
        "This deletes the folder and the 5 patches in it from disk.\n"
        "[Delete]");
  app.confirm();
  app.expect("\npatches/\n" + std::string(kPadsDetached) +
             "success: Deleted \"pads\". [Undo]\n");
  app.check_undo(before, "success: Restored \"pads\".");
}

TEST_CASE("a file leaves with its rating") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.rate("patches/lead.dmp", 3);
  app.open("patches/lead.dmp");
  const auto before = app.text();
  const auto remove = [&app](Trash trash) {
    megatoy::status::clear();
    fake_desktop.trash = trash;
    request_patch_deletion(app.context, app.entry("patches/lead.dmp"));
  };

  remove(Trash::Works);
  CHECK(app.question() == "Move to Bin?\n"
                          "Move \"lead\" to the Bin?\n"
                          "\n"
                          "This moves it to the Bin.\n"
                          "[Move to Bin]");
  app.confirm();
  app.expect(R"(
bin/lead.dmp 4
bin/lead.dmp.json rated 3
patches/
active "lead" 4
success: Moved "lead" to the Bin. [Undo]
)");
  app.check_undo(before, "success: Restored \"lead\".");

  remove(Trash::Missing);
  CHECK(app.question() ==
        "Delete Patch?\nDelete \"lead\"?\n\nThis deletes it from disk.\n"
        "[Delete]");
  app.confirm();
  app.expect(R"(
patches/
active "lead" 4
success: Deleted "lead". [Undo]
)");
  // Nothing is put back over what has taken its place.
  app.add("patches/lead.dmp", 1);
  app.press("Undo");
  app.expect(R"(
patches/lead.dmp 1
active "lead" 4
error: Could not restore "lead".
)");
}

TEST_CASE("a trash may refuse a file or not say where it went") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.open("patches/lead.dmp");
  const auto before = app.text();

  fake_desktop.trash = Trash::Refuses;
  request_patch_deletion(app.context, app.entry("patches/lead.dmp"));
  app.confirm();
  app.expect(before + "error: Could not move \"lead\" to the Bin. [" +
             platform::reveal_in_file_manager_label() + "]\n");

  megatoy::status::clear();
  fake_desktop.trash = Trash::KeepsPlaceSecret;
  request_patch_deletion(app.context, app.entry("patches/lead.dmp"));
  app.confirm();
  app.expect(R"(
bin/lead.dmp 4
patches/
active "lead" 4
success: Moved "lead" to the Bin.
)");
}

TEST_CASE("banks are deleted as files and the workspace folder never") {
  LibraryApp app;
  app.add_pads();
  request_patch_deletion(app.context, app.entry("patches/pads/bank.opm"));
  CHECK(app.question() == "Move to Bin?\nMove \"bank\" to the Bin?\n\nThis "
                          "moves it to the Bin.\n[Move to Bin]");
  app.state.danger_confirmation.reset();
  request_patch_deletion(app.context, app.entry("patches/pads/bank.opm/1_v2"));
  request_patch_deletion(app.context, app.entry("patches"));
  request_patch_rename(app.context, app.entry("patches/pads/bank.opm/1_v2"));
  CHECK(app.question() == "");
}

TEST_CASE("a duplicate is written where the dialog says and opened") {
  LibraryApp app;
  app.add_pads();
  request_patch_duplicate(app.context, app.entry("patches/pads/warm.dmp"));
  CHECK(fake_desktop.offered == app.folder / "pads/warm copy.dmp");
  fake_desktop.result = platform::file_dialog::DialogResult::Error;
  request_patch_duplicate(app.context, app.entry("patches/pads/warm.dmp"));
  fake_desktop.choose(app.root / "gone/warm.dmp");
  request_patch_duplicate(app.context, app.entry("patches/pads/warm.dmp"));
  fake_desktop.choose(app.folder / "soft");
  request_patch_duplicate(app.context, app.entry("patches/pads/warm.dmp"));
  CHECK(app.state.reveal_document == app.session.active_document_id());
  // From a bank, and to a folder outside the workspace.
  fake_desktop.choose(app.root / "other.tfi");
  request_patch_duplicate(app.context, app.entry("patches/pads/bank.opm/1_v2"));
  CHECK(fake_desktop.offered == app.folder / "pads/v2 copy.dmp");
  app.expect(R"(
other.tfi 2
patches/.ym2612/soft.dmp.json rated 2
patches/pads/.ym2612/warm.dmp.json rated 2
patches/pads/bank.opm 1 2
patches/pads/pack.ginpkg 5 6
patches/pads/warm.dmp 4
patches/soft.dmp 4
open "pack" 6 patches/pads/pack.ginpkg/latest
open "warm" 7 modified patches/pads/warm.dmp
open "soft" 4 patches/soft.dmp
active "other" 2 /other.tfi
error: Failed to save patch
error: Failed to write gone/warm.dmp
success: Saved patches/soft.dmp
success: Saved other.tfi
)");
}

TEST_CASE("a duplicate named in megatoy's dialog is listed once") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.rate("patches/lead.dmp", 3);
  auto &duplicate = app.state.patch_duplicate_state;
  duplicate.patch = make_patch(4);
  duplicate.metadata = app.entry("patches/lead.dmp").metadata;
  const auto before = app.repository.revision();
  save_patch_duplicate(
      app.context,
      {.stem = "lead copy", .extension = ".dmp", .folder = app.folder});
  CHECK(app.repository.revision() == before + 1);
  CHECK(app.entry("patches/lead copy.dmp").metadata->star_rating == 3);
  app.expect(R"(
patches/.ym2612/lead copy.dmp.json rated 3
patches/.ym2612/lead.dmp.json rated 3
patches/lead copy.dmp 4
patches/lead.dmp 4
active "lead copy" 4 patches/lead copy.dmp
success: Saved patches/lead copy.dmp
)");
}

TEST_CASE("a duplicate of a read only or unreadable patch") {
  LibraryApp app;
  app.add("patches/lead.dmp", 4);
  app.rate("patches/lead.dmp", 3);
  write_text(app.folder / "broken.dmp", "broken");
  app.repository.refresh();
  request_patch_duplicate(app.context, app.entry("patches/broken.dmp"));

  app.add_workspace_folder(app.root / "other");
  app.services.preference_manager.set_last_save_directory(app.root / "other");
  set_read_only(app.services.preference_manager.workspace(), app.folder);
  app.repository.refresh();
  fake_desktop.choose(app.root / "other/lead.dmp");
  request_patch_duplicate(app.context, app.entry("patches/lead.dmp"));
  CHECK(fake_desktop.offered == app.root / "other/lead copy.dmp");
  app.expect(R"(
other/.ym2612/lead.dmp.json rated 3
other/lead.dmp 4
patches/.ym2612/lead.dmp.json rated 3
patches/broken.dmp broken
patches/lead.dmp 4
active "lead" 4 other/lead.dmp
error: Could not read "broken".
success: Saved other/lead.dmp
)");
}

} // namespace
