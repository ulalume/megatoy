#include "app/file_prompts.hpp"
#include "gui/os_file_drop.hpp"
#include "gui/ui_frame_contexts.hpp"
#include "patches/background_folder_scan.hpp"
#include "support/app_ui.hpp"
#include "support/library_app.hpp"

#include <thread>

namespace {

namespace fs = std::filesystem;
using namespace ui::renderer_detail;

void drop(LibraryApp &app, const fs::path &path) {
  auto environment = make_drop_environment(app.context);
  drop_actions::handle_drop(environment, path);
}

/// A folder joins the workspace once a worker has read it.
void finish_scan() {
  namespace scan = patches::background_folder_scan;
  while (scan::status().active) {
    scan::poll_completion();
    std::this_thread::yield();
  }
}

TEST_CASE("a dropped file opens and one with several patches asks which") {
  LibraryApp app;
  add_patch(app.root / "disk/solo.dmp", 4);
  app.add_bank("disk/bank.opm", {1, 2, 6});
  AppUi window(app);
  auto pick = FrameContexts(window.context).patch_drop;

  drop(app, app.root / "disk/solo.dmp");
  app.edit(5);
  const auto before = app.text();
  drop(app, app.root / "disk/bank.opm");
  CHECK(pick.drop_state.show_picker_for_multiple_instruments);
  CHECK(pick.drop_state.instruments.size() == 3);
  pick.cancel_selection();
  CHECK(pick.drop_state.instruments.empty());
  drop(app, app.root / "disk/bank.opm");
  pick.apply_selection(3);
  CHECK(pick.drop_state.instruments.empty());
  app.expect(before);

  drop(app, app.root / "disk/bank.opm");
  pick.apply_selection(2);
  CHECK(pick.drop_state.instruments.empty());
  app.expect(R"(
disk/bank.opm 1 2 6
disk/solo.dmp 4
patches/
open "solo" 5 modified /disk/solo.dmp
active "v6" 6 /disk/bank.opm
)");
}

TEST_CASE("a dropped file that cannot be read only says so") {
  LibraryApp app;
  write_text(app.root / "disk/notes.txt", "notes");
  write_text(app.root / "disk/broken.dmp", "broken");
  app.add_bank("disk/bank.opm", {1, 2});
  const auto before = app.text();
  drop(app, app.root / "disk/bank.opm");
  drop(app, app.root / "disk/notes.txt");
  CHECK(app.state.drop_state.instruments.empty());
  drop(app, app.root / "disk/broken.dmp");
  drop(app, app.root / "disk/missing.dmp");
  app.expect(before + R"(error: Unsupported file extension: .txt
error: Failed to load DefleMask Preset patch.
error: File not found: disk/missing.dmp
)");
}

TEST_CASE("a drop onto one place leaves the documents alone") {
  LibraryApp app;
  add_patch(app.root / "disk/solo.dmp", 4);
  app.add_bank("disk/bank.opm", {1, 2});
  const auto before = app.text();
  std::string taken;
  auto environment = make_drop_environment(app.context);
  const auto drop_into = [&](const char *path) {
    drop_actions::handle_drop_into(
        environment, app.root / path,
        [&taken](const ym2612::Patch &patch, const fs::path &file) {
          taken += file.filename().string() + " " +
                   std::to_string(patch.instrument.algorithm) + "\n";
        });
  };
  drop_into("disk/solo.dmp");
  drop_into("disk/bank.opm");
  drop_actions::apply_selection(environment, 1);
  CHECK(taken == "solo.dmp 4\nbank.opm 2\n");
  drop_into("disk");
  CHECK(taken == "solo.dmp 4\nbank.opm 2\n");
  app.expect(before + "error: Drop a patch file here, not a folder.\n");
}

TEST_CASE("a dropped or picked folder joins the workspace") {
  LibraryApp app;
  add_patch(app.root / "disk/deep/solo.dmp", 4);
  add_patch(app.root / "more/bass.dmp", 5);
  const auto &workspace = app.services.preference_manager.workspace();
  const auto before = app.text();
  const auto pick = [&app] {
    ui::request_add_workspace_folder(app.services.preference_manager,
                                     [&app] { app.session.sync_workspace(); },
                                     {});
    finish_scan();
  };

  drop(app, app.root / "disk/deep");
  finish_scan();
  CHECK(app.entry("disk/deep/solo.dmp").name == "solo");
  drop(app, app.root / "disk/deep");
  finish_scan();
  drop(app, app.root / "disk");
  CHECK(app.question() ==
        "Merge Folders?\n\"disk\" holds \"deep\", already in the workspace. "
        "Merge it into \"disk\"?\n\nRatings and icons are kept.\n[OK]");
  app.confirm();
  finish_scan();
  drop(app, app.root / "disk/deep");
  pick();
  fake_desktop.choose(app.root / "more");
  pick();
  CHECK(app.entry("more/bass.dmp").name == "bass");
  CHECK(workspace.paths() == std::vector<fs::path>{app.folder,
                                                   app.root / "disk",
                                                   app.root / "more"});
  app.expect(before + R"(success: Added "deep" to the workspace.
warning: "deep" is already in the workspace.
info: "deep" is now part of "disk".
success: Added "disk" to the workspace.
warning: "deep" is already in the workspace, inside "disk".
)");
}

TEST_CASE("dropped files are handed over once and after they are let go of") {
  namespace files = ui::os_file_drop;
  using Paths = std::vector<fs::path>;
  files::begin();
  files::add("a.dmp");
  files::moved();
  CHECK(files::take().empty());
  files::complete();
  CHECK(files::take() == Paths{"a.dmp"});
  CHECK(files::take().empty());
  // A drop onto the app's icon has no drag before it.
  files::add("b.dmp");
  files::add("c.dmp");
  files::complete();
  CHECK(files::take() == (Paths{"b.dmp", "c.dmp"}));
  // A drag that starts anew forgets the last one.
  files::add("d.dmp");
  files::begin();
  files::complete();
  CHECK(files::take().empty());
}

} // namespace
