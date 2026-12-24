#include "support/files.hpp"
#include "support/package.hpp"
#include "support/session_test_environment.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

using session_tests::LaunchedEnvironment;

/// Opens `entry` behind the document that is active.
patches::DocumentId open_behind(patches::PatchSession &session,
                                const patches::PatchEntry &entry) {
  const auto active = session.active_document_id();
  const auto opened = session.open_or_activate(entry, /*pinned=*/true,
                                               /*reuse_preview=*/false);
  CHECK(opened.has_value());
  CHECK(session.activate(active));
  return opened.value_or(0);
}

/// The one document open as a preview, if any.
std::optional<patches::DocumentId>
preview_of(const patches::PatchSession &session) {
  std::optional<patches::DocumentId> preview;
  for (const auto &document : session.documents()) {
    if (!document->pinned()) {
      CHECK(!preview);
      preview = document->id();
    }
  }
  return preview;
}

TEST_CASE("open activate close") {
  LaunchedEnvironment env;
  auto &session = env.session;
  CHECK(session.documents().size() == 1);
  const auto first = session.active_document_id();
  // The document a session starts with is a preview.
  CHECK(!session.active_document().pinned());

  const auto second = session.open_document(make_patch(2), {});
  const auto third = session.open_document(make_patch(3), {});
  CHECK(second != first);
  CHECK(third != first);
  CHECK(third != second);
  CHECK(session.documents().size() == 3);
  // Opening does not activate.
  CHECK(session.active_document_id() == first);

  CHECK(session.activate(second));
  CHECK(session.active_document_id() == second);
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(!session.activate(9999));
  CHECK(session.active_document_id() == second);

  // Closing an inactive document leaves the active one alone.
  CHECK(session.close_document(first));
  CHECK(session.active_document_id() == second);
  CHECK(session.find_document(first) == nullptr);
  CHECK(!session.close_document(first));

  // Closing the active one activates the next, or failing that the previous.
  const auto fourth = session.open_document(make_patch(4), {});
  CHECK(session.activate(third));
  CHECK(session.close_document(third));
  CHECK(session.active_document_id() == fourth);
  CHECK(session.close_document(fourth));
  CHECK(session.active_document_id() == second);
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(!session.close_document(9999));

  // Ids are never handed out twice.
  const auto fifth = session.open_document(make_patch(6), {});
  CHECK(fifth != first);
  CHECK(fifth != second);
  CHECK(fifth != third);
  CHECK(fifth != fourth);
  CHECK(session.find_document(fifth)->id() == fifth);
  CHECK(session.find_document(fifth)->pinned());
  const auto preview = session.open_document(make_patch(5), {}, false);
  CHECK(!session.find_document(preview)->pinned());
}

TEST_CASE("last default document cannot close") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto first = session.active_document_id();
  CHECK(!session.can_close_document(first));
  CHECK(!session.can_close_document(9999));

  const auto second = session.open_document(make_patch(2), {});
  CHECK(session.can_close_document(first));
  CHECK(session.close_document(first));
  // The last document closes while it holds a patch of its own, and leaves
  // the default one behind.
  CHECK(session.can_close_document(second));
  CHECK(session.close_document(second));
  const auto replacement = session.active_document_id();
  CHECK(!session.can_close_document(replacement));

  session.current_patch().instrument.algorithm ^= 1;
  CHECK(session.can_close_document(replacement));
}

TEST_CASE("activation reaches the chip") {
  session_tests::PlayedEnvironment env;
  auto &session = env.session;
  CHECK(env.audio.initialize(44100));
  session.current_patch() = make_patch(1);
  CHECK(env.player.update());
  CHECK(!env.player.update());

  const auto other = session.open_document(make_patch(6), {});
  CHECK(!env.player.update());
  CHECK(session.activate(other));
  CHECK(env.player.update());
  CHECK(!env.player.update());
  env.audio.shutdown();
}

TEST_CASE("find by selection path") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto warm = env.folder / "warm.dmp";
  const auto cold = env.folder / "cold.dmp";
  add_patch(warm, 1);
  add_patch(cold, 2);
  session.repository().refresh();

  const auto warm_id = open_behind(session, env.entry_at(warm));
  CHECK(file_label(session, warm_id) == env.relative(warm));
  CHECK(session.find_document(warm_id)->patch().name == "warm");
  CHECK(!session.find_document(warm_id)->is_modified());

  CHECK(session.open_path(warm, true) == warm_id);
  CHECK(session.open_path(warm, true) == warm_id);
  CHECK(session.open_path(cold, true) != warm_id);
  CHECK(!session.open_path({}, true));

  // A fresh document without a file matches nothing either.
  session.open_document(make_patch(3), {});
  CHECK(!session.open_path({}, true));
}

TEST_CASE("modified per document") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto first = session.active_document_id();
  const auto second = session.open_document(make_patch(2), {});
  CHECK(session.modified_document_count() == 0);

  session.find_document(second)->patch().instrument.feedback = 3;
  CHECK(session.find_document(second)->is_modified());
  CHECK(!session.find_document(first)->is_modified());
  CHECK(!session.is_modified());
  CHECK(session.modified_document_count() == 1);

  session.current_patch().instrument.feedback = 5;
  CHECK(session.is_modified());
  CHECK(session.modified_document_count() == 2);

  session.active_document().mark_as_clean();
  CHECK(session.modified_document_count() == 1);
  session.mark_all_clean();
  CHECK(session.modified_document_count() == 0);
}

TEST_CASE("rename and move follow inactive documents") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto pads = env.folder / "pads";
  const auto shelf = env.folder / "shelf";
  add_patch(pads / "warm.dmp", 1);
  add_patch(shelf / "filler.dmp", 2);
  add_patch(env.folder / "lead.dmp", 3);
  session.repository().refresh();

  // The active document is somewhere else entirely.
  CHECK(session.open_or_activate(env.entry_at(env.folder / "lead.dmp"),
                                 /*pinned=*/true));
  const auto active_path = file_label(session);
  CHECK(env.preferences.last_patch_path() == active_path);

  const auto warm = open_behind(session, env.entry_at(pads / "warm.dmp"));

  CHECK(session.rename_patch(env.entry_at(pads), "warm pads"));
  const auto renamed = env.folder / "warm pads" / "warm.dmp";
  CHECK(file_label(session, warm) == env.relative(renamed));
  CHECK(patch_label(session, *session.find_document(warm)) ==
        env.relative(renamed));
  CHECK(file_label(session) == active_path);
  // The remembered path belongs to the active document.
  CHECK(env.preferences.last_patch_path() == active_path);

  CHECK(session.move_patch(env.entry_at(env.folder / "warm pads"),
                           env.entry_at(shelf)));
  const auto moved = shelf / "warm pads" / "warm.dmp";
  CHECK(fs::exists(moved));
  CHECK(file_label(session, warm) == env.relative(moved));
  CHECK(file_label(session) == active_path);
  CHECK(env.preferences.last_patch_path() == active_path);

  // Renaming the file itself renames the patch in that document only.
  CHECK(session.rename_patch(env.entry_at(moved), "warmer"));
  const auto warmer = shelf / "warm pads" / "warmer.dmp";
  CHECK(file_label(session, warm) == env.relative(warmer));
  CHECK(session.find_document(warm)->patch().name == "warmer");
  CHECK(!session.find_document(warm)->is_modified());
  CHECK(session.current_patch().name == "lead");

  // A package opens like a folder in the browser and is a file all the same.
  add_patch(shelf / "drums.ginpkg", 5);
  session.repository().refresh();
  const auto drums = env.entry_at(shelf / "drums.ginpkg");
  const auto latest = open_behind(session, drums.children.front());
  CHECK(session.rename_patch(drums, "kit"));
  const auto kit = shelf / "kit.ginpkg";
  CHECK(fs::exists(kit));
  CHECK(file_label(session, latest) == env.relative(kit));
  CHECK(patch_label(session, *session.find_document(latest)) ==
        env.relative(kit) + "/latest");
}

TEST_CASE("an instrument keeps its name when its bank is renamed") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto bank = env.folder / "pads" / "bank.mml";
  auto patch = make_patch(3);
  patch.name = "warm";
  fs::create_directories(bank.parent_path());
  CHECK(formats::write_patch(patch, bank));
  session.repository().refresh();
  const auto instrument =
      open_behind(session, env.entry_at(bank).children.front());
  const auto *document = session.find_document(instrument);
  CHECK(document->patch().name == "warm");

  CHECK(session.rename_patch(env.entry_at(bank), "kit"));
  CHECK(document->patch().name == "warm");
  CHECK(session.rename_patch(env.entry_at(env.folder / "pads"), "shelf"));
  CHECK(document->patch().name == "warm");
  CHECK(!document->is_modified());
  CHECK(session.document_entry(*document) != nullptr);
}

TEST_CASE("an instrument called after its bank follows its name") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto bank = env.folder / "bank.opm";
  add_bank(bank, {1, 2}, /*named=*/false);
  session.repository().refresh();
  const auto *document = session.find_document(
      open_behind(session, env.entry_at(bank).children.at(1)));
  CHECK(document->patch().name == "bank_1");

  CHECK(session.rename_patch(env.entry_at(bank), "kit"));
  CHECK(document->patch().name == "kit_1");
  CHECK(!document->is_modified());
  CHECK(session.document_entry(*document) ==
        &session.repository()
             .find_by_full_path(env.folder / "kit.opm")
             ->children.at(1));
}

TEST_CASE("a package without a name goes by its file's") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto file = env.folder / "pack.ginpkg";
  add_patch(file, 1);
  add_patch(file, 2);
  auto files = read_package_files(file);
  for (auto &[name, text] : files) {
    const std::string named = "\"name\": \"pack\"";
    if (const auto at = text.find(named); at != std::string::npos) {
      text.replace(at, named.size(), "\"name\": \"\"");
    }
  }
  write_package_files(file, files);
  session.repository().refresh();
  const auto package = env.entry_at(file);
  CHECK(package.children.front().name == "Latest");
  for (const auto &item : package.children) {
    const auto *document = session.find_document(open_behind(session, item));
    CHECK(document->patch().name == "pack");
    CHECK(!document->is_modified());
  }

  CHECK(session.delete_patch(package));
  CHECK(patches::document_label(*session.documents().back()) == "pack");
}

TEST_CASE("delete clears every document showing it") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto doomed = env.folder / "doomed.dmp";
  const auto kept = env.folder / "kept.dmp";
  add_patch(doomed, 1);
  add_patch(kept, 2);
  session.repository().refresh();

  CHECK(session.open_or_activate(env.entry_at(kept), /*pinned=*/true));
  const auto inactive = open_behind(session, env.entry_at(doomed));

  CHECK(session.delete_patch(env.entry_at(doomed)));
  CHECK(!fs::exists(doomed));
  CHECK(file_label(session, inactive).empty());
  CHECK(patch_label(session, *session.find_document(inactive)).empty());
  CHECK(file_label(session) == env.relative(kept));
  CHECK(env.preferences.last_patch_path() == env.relative(kept));

  // The active document's own file: it and the preference both let go.
  CHECK(session.delete_patch(env.entry_at(kept)));
  CHECK(file_label(session).empty());
  CHECK(env.preferences.last_patch_path().empty());
}

TEST_CASE("workspace relabel follows every document") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto other = env.root / "other" / "patches";
  fs::create_directories(other);
  CHECK(env.preferences.add_workspace_folder(other));
  session.sync_workspace();

  const auto saved = other / "same.dmp";
  add_patch(saved, 4);
  session.repository().refresh();
  const auto inactive = open_behind(session, env.entry_at(saved));
  const auto before = file_label(session, inactive);
  set_file(session, saved);
  CHECK(file_label(session) == before);

  CHECK(env.preferences.remove_workspace_folder(env.folder));
  session.sync_workspace();
  const auto after = file_label(session, inactive);
  CHECK(after != before);
  CHECK(!after.empty());
  CHECK(session.repository().to_absolute_path(after) == saved);
  CHECK(file_label(session) == after);
}

TEST_CASE("snapshot per document") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto first = session.active_document_id();
  const auto first_before = session.capture_snapshot();
  const auto second = session.open_document(make_patch(2), {});
  const auto snapshot = session.find_document(second)->capture_snapshot();

  session.find_document(second)->patch().instrument.algorithm = 7;
  session.restore_snapshot(second, snapshot);
  CHECK(session.find_document(second)->patch().instrument.algorithm == 2);
  CHECK(!session.find_document(second)->is_modified());
  CHECK(session.active_document_id() == first);
  CHECK(session.capture_snapshot() == first_before);

  // Restoring into a closed document does nothing.
  CHECK(session.close_document(second));
  session.restore_snapshot(second, snapshot);
  CHECK(session.documents().size() == 1);
  CHECK(session.capture_snapshot() == first_before);
}

/// With three patches in the folder.
struct BrowserFixture : LaunchedEnvironment {
  fs::path warm = folder / "warm.dmp";
  fs::path cold = folder / "cold.dmp";
  fs::path lead = folder / "lead.dmp";

  BrowserFixture() {
    add_patch(warm, 1);
    add_patch(cold, 2);
    add_patch(lead, 3);
    session.repository().refresh();
  }
};

TEST_CASE("preview is reused") {
  BrowserFixture env;
  auto &session = env.session;
  const auto preview = session.active_document_id();

  const auto warm = session.open_or_activate(env.entry_at(env.warm), false);
  CHECK(warm == preview);
  CHECK(session.documents().size() == 1);
  CHECK(session.active_document_id() == preview);
  CHECK(file_label(session) == env.relative(env.warm));
  CHECK(session.current_patch().instrument.algorithm == 1);
  CHECK(!session.active_document().pinned());
  CHECK(env.preferences.last_patch_path() == env.relative(env.warm));

  const auto cold = session.open_or_activate(env.entry_at(env.cold), false);
  CHECK(cold == preview);
  CHECK(session.documents().size() == 1);
  CHECK(file_label(session) == env.relative(env.cold));
  CHECK(patch_label(session) == env.relative(env.cold));
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(!session.is_modified());
  CHECK(preview_of(session) == preview);
}

TEST_CASE("open beside preview") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), false);
  CHECK(warm.has_value());

  const auto cold = session.open_or_activate(env.entry_at(env.cold), true,
                                             /*reuse_preview=*/false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.active_document_id() == *cold);
  CHECK(session.find_document(*cold)->pinned());
  CHECK(preview_of(session) == warm);
  CHECK(file_label(session, *warm) == env.relative(env.warm));
}

/// Write `patch` over `path` as another program would, later than before.
void write_outside(const ym2612::Patch &patch, const fs::path &path) {
  const auto before = fs::last_write_time(path);
  CHECK(formats::write_patch(patch, path));
  fs::last_write_time(path, before + std::chrono::seconds(2));
}

TEST_CASE("outside write is reported once") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  CHECK(warm.has_value());
  CHECK(session.take_disk_versions().empty());

  write_outside(make_patch(5), env.warm);
  session.repository().refresh();
  // It is in the workspace, not outside.
  CHECK(!session.outside_file_changed());
  const auto versions = session.take_disk_versions();
  CHECK(versions.size() == 1);
  CHECK(versions.front().document == *warm);
  CHECK(versions.front().patch.instrument.algorithm == 5);
  CHECK(session.take_disk_versions().empty());

  session.accept_disk_version(*warm, versions.front().patch, true);
  CHECK(session.find_document(*warm)->patch().instrument.algorithm == 5);
  CHECK(!session.find_document(*warm)->is_modified());
}

TEST_CASE("own save is not reported") {
  BrowserFixture env;
  auto &session = env.session;
  CHECK(session.open_or_activate(env.entry_at(env.warm), true));
  session.current_patch().instrument.algorithm = 4;
  CHECK(session.save_current_patch().is_success());
  session.repository().refresh();
  CHECK(session.take_disk_versions().empty());
}

TEST_CASE("keeping edits over an outside write") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  session.current_patch().instrument.algorithm = 6;

  write_outside(make_patch(5), env.warm);
  session.repository().refresh();
  const auto versions = session.take_disk_versions();
  CHECK(versions.size() == 1);
  const auto *document = session.find_document(*warm);
  CHECK(document->patch().instrument.algorithm == 6);
  CHECK(document->original_patch().instrument.algorithm == 1);

  session.accept_disk_version(*warm, versions.front().patch, false);
  CHECK(document->patch().instrument.algorithm == 6);
  CHECK(document->original_patch().instrument.algorithm == 5);
  CHECK(document->is_modified());
  CHECK(session.take_disk_versions().empty());
}

TEST_CASE("rating and icon are kept with the entry") {
  BrowserFixture env;
  auto &session = env.session;
  CHECK(session.set_entry_rating(env.entry_at(env.warm), 4));
  CHECK(session.set_entry_icon(env.entry_at(env.warm), "pad"));

  const auto entry = env.entry_at(env.warm);
  CHECK(entry.metadata.has_value());
  CHECK(entry.metadata->star_rating == 4);
  CHECK(entry.metadata->icon == "pad");

  CHECK(session.set_entry_rating(env.entry_at(env.warm), 0));
  CHECK(env.entry_at(env.warm).metadata->star_rating == 0);
  CHECK(env.entry_at(env.warm).metadata->icon == "pad");
}

TEST_CASE("a nested folder is folded into the outer one") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto bass = env.folder / "bass";
  const auto lead = bass / "lead.dmp";
  add_patch(lead, 3);

  // Only the inner folder at first, with a rating and an open document.
  env.preferences.workspace().set_paths({bass});
  session.sync_workspace();
  CHECK(session.set_entry_rating(env.entry_at(lead), 4));
  const auto opened = session.open_or_activate(env.entry_at(lead), true);
  CHECK(opened.has_value());
  session.remember_open_documents();
  const auto inner_path = file_label(session, *opened);

  // Saved like this before nesting was turned away: the outer one beside it.
  env.preferences.workspace().set_paths({bass, env.folder});
  session.sync_workspace();

  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(env.preferences.workspace().folders().front().path == env.folder);
  const auto *document = session.find_document(*opened);
  CHECK(file_label(session, *document) != inner_path);
  CHECK(session.repository().to_absolute_path(file_label(session, *document)) ==
        lead);
  CHECK(session.repository().to_absolute_path(
            patch_label(session, *document)) == lead);
  CHECK(env.preferences.open_patches().size() == 1);
  CHECK(env.preferences.open_patches().front().path ==
        file_label(session, *document));
  const auto entry = env.entry_at(lead);
  CHECK(entry.metadata.has_value());
  CHECK(entry.metadata->star_rating == 4);

  // Opening it again finds the same document.
  CHECK(session.open_or_activate(env.entry_at(lead), true) == opened);
  CHECK(session.open_path(lead, true) == opened);
}

TEST_CASE("nesting saved earlier is folded when a session starts") {
  LaunchedEnvironment env;
  const auto bass = env.folder / "bass";
  const auto lead = bass / "lead.dmp";
  add_patch(lead, 3);
  env.preferences.workspace().set_paths({bass});
  env.session.sync_workspace();
  CHECK(env.session.set_entry_rating(env.entry_at(lead), 2));

  env.preferences.workspace().set_paths({bass, env.folder});
  patches::PatchSession started(env.directories, env.preferences);
  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(env.preferences.workspace().folders().front().path == env.folder);
  const auto *entry = started.find_entry(
      started.repository().to_relative_path(lead).generic_string());
  CHECK(entry != nullptr);
  CHECK(entry->metadata.has_value());
  CHECK(entry->metadata->star_rating == 2);
}

TEST_CASE("display path tells same named folders apart") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto other = env.root / "elsewhere" / "patches";
  const auto file = other / "lead.dmp";
  add_patch(file, 3);
  env.preferences.workspace().set_paths({env.folder, other});
  session.sync_workspace();
  const auto relative = env.relative(file);
  CHECK(relative == "patches (2)/lead.dmp");
  CHECK(session.repository().display_path(relative) ==
        "elsewhere/patches/lead.dmp");
  const auto &root = session.repository().tree()[1];
  CHECK(root.name == "patches");
  CHECK(root.telling_parents == "elsewhere/");
  CHECK(session.repository().display_path("/not/in/the/tree.dmp") ==
        "/not/in/the/tree.dmp");
}

TEST_CASE("open entry activates open document") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  CHECK(warm.has_value());
  CHECK(session.find_document(*warm)->pinned());
  const auto cold = session.open_or_activate(env.entry_at(env.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.active_document_id() == *cold);

  CHECK(session.open_or_activate(env.entry_at(env.warm), false) == warm);
  CHECK(session.active_document_id() == *warm);
  CHECK(session.documents().size() == 2);
  // The preview stays where it is.
  CHECK(preview_of(session) == cold);
  CHECK(file_label(session, *cold) == env.relative(env.cold));
}

TEST_CASE("modified preview is kept") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), false);
  CHECK(warm.has_value());
  session.current_patch().instrument.feedback = 6;

  const auto cold = session.open_or_activate(env.entry_at(env.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.find_document(*warm)->pinned());
  CHECK(session.find_document(*warm)->is_modified());
  CHECK(file_label(session, *warm) == env.relative(env.warm));
  CHECK(!session.find_document(*cold)->pinned());
  CHECK(session.active_document_id() == *cold);
  CHECK(preview_of(session) == cold);
}

TEST_CASE("pinning") {
  BrowserFixture env;
  auto &session = env.session;

  // A double click opens and keeps it at once.
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  CHECK(warm.has_value());
  CHECK(session.find_document(*warm)->pinned());
  CHECK(!preview_of(session));

  // A single click and then a double click on the same entry.
  const auto cold = session.open_or_activate(env.entry_at(env.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(!session.find_document(*cold)->pinned());
  CHECK(session.open_or_activate(env.entry_at(env.cold), true) == cold);
  CHECK(session.find_document(*cold)->pinned());
  CHECK(session.documents().size() == 2);

  const auto lead = session.open_or_activate(env.entry_at(env.lead), false);
  CHECK(lead.has_value());
  CHECK(*lead != *cold);
  CHECK(*lead != *warm);
  CHECK(session.documents().size() == 3);
  CHECK(session.pin(*lead));
  CHECK(!session.pin(9999));
  CHECK(!preview_of(session));

  // Only one preview at a time: the next one opens beside the kept ones and
  // then keeps being reused.
  const auto again = session.open_or_activate(env.entry_at(env.warm), false);
  CHECK(again == warm);
  CHECK(!preview_of(session));
  session.close_document(*warm);
  const auto preview = session.open_or_activate(env.entry_at(env.warm), false);
  CHECK(preview.has_value());
  const auto reused = session.open_or_activate(env.entry_at(env.cold), false);
  CHECK(reused == cold);
  std::size_t previews = 0;
  for (const auto &document : session.documents()) {
    previews += document->pinned() ? 0 : 1;
  }
  CHECK(previews == 1);

  // Editing a preview pins it.
  CHECK(session.activate(*preview));
  session.current_patch().instrument.algorithm = 7;
  session.pin_modified_documents();
  CHECK(session.find_document(*preview)->pinned());
  CHECK(!preview_of(session));
}

TEST_CASE("closing the last leaves a default preview") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  CHECK(warm.has_value());
  CHECK(session.documents().size() == 1);

  CHECK(session.close_document(*warm));
  CHECK(session.documents().size() == 1);
  CHECK(session.find_document(*warm) == nullptr);
  CHECK(session.active_document_id() != *warm);
  CHECK(!session.active_document().pinned());
  CHECK(!session.is_modified());
  CHECK(session.current_patch() == session.default_patch());
}

TEST_CASE("dropped patch follows the preview rules") {
  BrowserFixture env;
  auto &session = env.session;
  const auto outside = env.root / "dropped.dmp";
  add_patch(outside, 5);

  const auto first =
      session.open_or_activate_patch(make_patch(5), outside, false);
  CHECK(session.documents().size() == 1);
  CHECK(!session.find_document(first)->pinned());
  CHECK(session.current_patch().instrument.algorithm == 5);

  // The same file again is the same document.
  CHECK(session.open_or_activate_patch(make_patch(5), outside, false) == first);
  // A different instrument from that file is not.
  CHECK(session.pin(first));
  const auto other =
      session.open_or_activate_patch(make_patch(6), outside, false);
  CHECK(other != first);
  CHECK(session.documents().size() == 2);
}

TEST_CASE("a file outside the workspace saves in place") {
  BrowserFixture env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  add_patch(outside, 5);

  const auto id = session.open_or_activate_patch(make_patch(5), outside, true);
  CHECK(session.can_save_in_place(session.active_document()));
  CHECK(session.writable_source_folder(session.active_document()) ==
        outside.parent_path());

  session.current_patch().instrument.algorithm = 2;
  CHECK(session.is_modified());
  CHECK(session.save_current_patch().is_success());
  CHECK(!session.is_modified());
  const auto saved = formats::load_patch_from_file(outside);
  CHECK(saved.status == formats::PatchLoadStatus::Success);
  CHECK(saved.patches[0].instrument.algorithm == 2);
  CHECK(session.active_document_id() == id);

  // It comes back with the open set, though the tree does not hold it.
  session.remember_open_documents();
  CHECK(session.close_document(id));
  CHECK(session.restore_open_documents());
  CHECK(file_label(session) == outside.generic_string());
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(session.can_save_in_place(session.active_document()));
}

TEST_CASE("a file outside the workspace reports outside writes") {
  BrowserFixture env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  add_patch(outside, 5);
  const auto id = session.open_or_activate_patch(
      formats::load_patch_from_file(outside).patches[0], outside, true);
  CHECK(!session.outside_file_changed());
  CHECK(session.take_disk_versions().empty());

  write_outside(make_patch(6), outside);
  CHECK(session.outside_file_changed());
  const auto versions = session.take_disk_versions();
  CHECK(versions.size() == 1);
  CHECK(versions.front().document == id);
  CHECK(versions.front().patch.name == "dropped");
  CHECK(versions.front().patch.instrument.algorithm == 6);
  // Each write is reported once.
  CHECK(!session.outside_file_changed());
  CHECK(session.take_disk_versions().empty());

  // Keeping the edits leaves the file's contents as what they differ from.
  session.current_patch().instrument.algorithm = 2;
  session.accept_disk_version(id, versions.front().patch, false);
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(session.is_modified());

  // A later write with other contents is reported again. One with the same
  // contents has nothing to tell.
  write_outside(make_patch(7), outside);
  auto again = session.take_disk_versions();
  CHECK(again.size() == 1);
  CHECK(again.front().patch.instrument.algorithm == 7);
  session.accept_disk_version(id, again.front().patch, false);
  write_outside(make_patch(7), outside);
  CHECK(session.outside_file_changed());
  CHECK(session.take_disk_versions().empty());

  // Its own save is not an outside write.
  CHECK(session.save_current_patch().is_success());
  CHECK(!session.outside_file_changed());
  CHECK(session.take_disk_versions().empty());
}

TEST_CASE("a file outside the workspace keeps its path through a sync") {
  BrowserFixture env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  add_patch(outside, 5);
  session.open_or_activate_patch(
      formats::load_patch_from_file(outside).patches[0], outside, true);
  CHECK(file_label(session) == outside.generic_string());
  session.sync_workspace();
  CHECK(file_label(session) == outside.generic_string());
  CHECK(session.can_save_in_place(session.active_document()));

  // Folding nested folders is a sync too, and it renames what is open.
  session.remember_open_documents();
  const auto bass = env.folder / "bass";
  fs::create_directories(bass);
  env.preferences.workspace().set_paths({bass, env.folder});
  session.sync_workspace();
  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(file_label(session) == outside.generic_string());
  CHECK(env.preferences.open_patches().size() == 1);
  CHECK(env.preferences.open_patches().front().path ==
        outside.generic_string());
}

TEST_CASE("an open package version survives a sync") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto package = env.folder / "lead.ginpkg";
  add_patch(package, 3);
  session.open_document(make_patch(3), {package, {}});
  auto &document = *session.documents().back();
  CHECK(patch_label(session, document).ends_with("/latest"));
  CHECK(session.activate(document.id()));
  document.set_source({package, "older"});
  const auto file_identity = file_label(session, document);

  session.sync_workspace();
  CHECK(file_label(session, document) == file_identity);
  CHECK(patch_label(session, document) == env.relative(package) + "/older");

  // A new label for its folder is followed too.
  const auto other = env.root / "elsewhere" / "patches";
  fs::create_directories(other);
  env.preferences.workspace().set_paths({other, env.folder});
  session.sync_workspace();
  CHECK(file_label(session, document) == env.relative(package));
  CHECK(file_label(session, document) != file_identity);
  CHECK(patch_label(session, document) == env.relative(package) + "/older");
}

TEST_CASE("presets and untitled do not save in place") {
  BrowserFixture env;
  auto &session = env.session;
  const auto preset =
      env.directories.paths().builtin_presets_root / "init.dmp";
  session.open_or_activate_patch(make_patch(5), preset, true);
  CHECK(!session.can_save_in_place(session.active_document()));

  session.open_new_document();
  CHECK(!session.can_save_in_place(session.active_document()));
}

TEST_CASE("new patch opens pinned") {
  BrowserFixture env;
  auto &session = env.session;
  const auto before = session.documents().size();
  const auto result = session.create_patch_in(env.folder, "fresh", ".dmp");
  CHECK(result.is_success());
  CHECK(file_label(session) == env.relative(env.folder / "fresh.dmp"));
  CHECK(session.active_document().pinned());
  // The unedited preview the session started with was taken over.
  CHECK(session.documents().size() == before);
}

TEST_CASE("new document is untitled") {
  BrowserFixture env;
  auto &session = env.session;
  const auto before = session.documents().size();
  const auto id = session.open_new_document();
  CHECK(session.active_document_id() == id);
  CHECK(session.active_document().pinned());
  CHECK(file_label(session).empty());
  CHECK(session.current_patch().name.empty());
  CHECK(session.current_patch().instrument ==
        session.default_patch().instrument);
  CHECK(!session.is_modified());
  // The unedited preview the session started with was taken over.
  CHECK(session.documents().size() == before);

  // A second one is another document.
  CHECK(session.open_new_document() != id);
  CHECK(session.documents().size() == before + 1);
}

TEST_CASE("without presets a session starts untitled and stays so") {
  session_tests::Environment env;
  auto &session = env.session;
  fs::remove(env.directories.paths().builtin_presets_root / "init.dmp");
  session.initialize_patch_defaults();
  CHECK(file_label(session).empty());
  CHECK(session.current_patch() == session.default_patch());
  CHECK(!session.is_modified());

  add_patch(env.folder / "pads" / "warm.dmp");
  session.repository().refresh();
  CHECK(session.rename_patch(env.entry_at(env.folder / "pads"), "soft"));
  CHECK(session.remove_copies({env.folder / "soft"}));
  CHECK(file_label(session).empty());
}

TEST_CASE("open documents round trip") {
  BrowserFixture env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  const auto cold = session.open_or_activate(env.entry_at(env.cold), true);
  const auto lead = session.open_or_activate(env.entry_at(env.lead), false);
  CHECK(warm);
  CHECK(cold);
  CHECK(lead);
  // Unsaved changes and documents without a file are not kept.
  session.find_document(*cold)->patch().instrument.feedback = 1;
  session.open_document(make_patch(4), {});
  CHECK(session.activate(*cold));
  session.remember_open_documents();

  CHECK(env.preferences.open_patches().size() == 3);
  CHECK(env.preferences.active_open_patch() == 1);

  // A fresh preference manager reads them back from disk.
  PreferenceManager preferences(env.directories);
  CHECK(preferences.open_patches() == env.preferences.open_patches());
  CHECK(preferences.active_open_patch() == 1);
  patches::PatchSession restored(env.directories, preferences);
  restored.sync_workspace();
  restored.initialize_patch_defaults();
  CHECK(restored.restore_open_documents());

  const auto &documents = restored.documents();
  CHECK(documents.size() == 3);
  CHECK(file_label(session, *documents[0]) == env.relative(env.warm));
  CHECK(file_label(session, *documents[1]) == env.relative(env.cold));
  CHECK(file_label(session, *documents[2]) == env.relative(env.lead));
  CHECK(documents[0]->pinned());
  CHECK(documents[1]->pinned());
  CHECK(!documents[2]->pinned());
  CHECK(restored.active_document_id() == documents[1]->id());
  CHECK(restored.modified_document_count() == 0);
  CHECK(restored.current_patch().instrument.feedback ==
        make_patch(2).instrument.feedback);
  CHECK(preferences.last_patch_path() == env.relative(env.cold));

  // A file that is gone is skipped.
  fs::remove(env.warm);
  restored.repository().refresh();
  patches::PatchSession again(env.directories, preferences);
  again.sync_workspace();
  CHECK(again.restore_open_documents());
  CHECK(again.documents().size() == 2);
  CHECK(file_label(again) == env.relative(env.cold));
}

TEST_CASE("a reload gives a file its unsaved changes back") {
  BrowserFixture env;
  auto &session = env.session;
  const auto cold = session.open_or_activate(env.entry_at(env.cold), true);
  const auto warm = session.open_or_activate(env.entry_at(env.warm), true);
  CHECK(cold);
  CHECK(warm);
  const auto path = session.remembered_path(session.active_document());
  CHECK(path == env.relative(env.warm));
  CHECK(session.activate(*cold));

  // The address may have cut the name short.
  auto changed = make_patch(1);
  changed.name = "wa";
  changed.instrument.feedback = 7;
  CHECK(session.reopen_changed(path, changed));
  CHECK(session.active_document_id() == *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.current_patch().instrument.feedback == 7);
  CHECK(session.current_patch().name == env.warm.stem().string());
  CHECK(session.is_modified());

  // A file that is not open is opened, and one without changes stays clean.
  CHECK(session.close_document(*warm));
  auto unchanged = make_patch(1);
  unchanged.name = "wa";
  CHECK(session.reopen_changed(path, unchanged));
  CHECK(session.remembered_path(session.active_document()) == path);
  CHECK(!session.is_modified());

  CHECK(!session.reopen_changed("patches/gone.dmp", changed));
  CHECK(!session.reopen_changed({}, changed));
  CHECK(!session.is_modified());
  session.open_new_document();
  CHECK(session.remembered_path(session.active_document()).empty());
}

TEST_CASE("a package outside the workspace opens again") {
  LaunchedEnvironment env;
  const auto package = env.root / "outside" / "kit.ginpkg";
  add_patch(package, 3);
  env.session.open_or_activate_patch(make_patch(3), package, /*pinned=*/true);
  env.session.remember_open_documents();

  patches::PatchSession restored(env.directories, env.preferences);
  CHECK(restored.restore_open_documents());
  CHECK(restored.active_document().source() ==
        patches::PatchSource{package, "latest"});
}

TEST_CASE("nothing to restore") {
  LaunchedEnvironment env;
  CHECK(!env.session.restore_open_documents());
  CHECK(env.session.documents().size() == 1);
}

TEST_CASE("failed loads preserve unsaved contents and paths") {
  LaunchedEnvironment env;
  auto &session = env.session;
  session.open_or_activate_patch(make_patch(2), env.folder / "original.dmp",
                                 /*pinned=*/false);
  session.current_patch().instrument.feedback = 5;
  const auto snapshot = session.capture_snapshot();
  const auto active = session.active_document_id();
  const auto remembered = env.preferences.last_patch_path();
  patches::PatchEntry missing;
  missing.full_path = env.folder / "missing.dmp";
  missing.relative_path = env.relative(missing.full_path);
  CHECK(!session.open_or_activate(missing, false));
  CHECK(!session.open_path(env.folder / "missing.dmp", true));
  CHECK(!session.restore_patch({}));
  CHECK(!session.restore_patch(missing.relative_path));
  CHECK(!session.find_entry(""));
  CHECK(!session.find_entry(missing.relative_path));
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.active_document_id() == active);
  CHECK(session.documents().size() == 1);
  CHECK(session.is_modified());
  CHECK(env.preferences.last_patch_path() == remembered);
}

TEST_CASE("rejected creation preserves the active document") {
  LaunchedEnvironment env;
  auto &session = env.session;
  session.current_patch().instrument.feedback = 4;
  const auto snapshot = session.capture_snapshot();
  const auto active = session.active_document_id();
  CHECK(!session.can_create_patch_in(env.root / "outside"));
  const auto outside =
      session.create_patch_in(env.root / "outside", "bass", ".dmp");
  CHECK(outside.is_error());
  CHECK(!outside.error_message.empty());
  CHECK(session.create_folder_in(env.root / "outside", "bass").is_error());
  for (const std::string stem : {"", "../escape", " bad", "a:b"}) {
    CHECK(session.create_patch_in(env.folder, stem, ".dmp").is_error());
    CHECK(session.create_folder_in(env.folder, stem).is_error());
  }
  const auto existing = env.folder / "existing.dmp";
  add_patch(existing, 3);
  CHECK(session.create_patch_in(env.folder, "existing", ".dmp").is_error());
  CHECK(formats::load_patch_from_file(existing)
            .patches.front()
            .instrument.algorithm == 3);
  CHECK(session.create_patch_in(env.folder, "unsupported", ".unknown")
            .is_error());
  CHECK(!fs::exists(env.folder / "unsupported.unknown"));
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.active_document_id() == active);
  CHECK(session.documents().size() == 1);
}

TEST_CASE("creating a folder keeps edits and lists the folder") {
  LaunchedEnvironment env;
  auto &session = env.session;
  session.current_patch().instrument.feedback = 5;
  const auto snapshot = session.capture_snapshot();
  const auto result = session.create_folder_in(env.folder, "Bass patches");
  CHECK(result.is_success());
  CHECK(result.path == env.folder / "Bass patches");
  CHECK(fs::is_directory(result.path));
  CHECK(env.entry_at(result.path).is_directory);
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.is_modified());
  CHECK(session.create_folder_in(env.folder, "Bass patches").is_error());
  CHECK(session.capture_snapshot() == snapshot);
}

TEST_CASE("save as writes where the prompt answers") {
  BrowserFixture env;
  auto &session = env.session;
  session.open_document(make_patch(4), {});
  session.current_patch().name = "lead";
  session.current_patch().instrument.feedback = 3;
  CHECK(session.is_modified());

  const auto target = env.root / "elsewhere";
  fs::create_directories(target);
  int asked = 0;
  patches::SavePathRequest request;
  auto answer = patches::SavePathAnswer{};
  session.set_save_path_prompt([&](const patches::SavePathRequest &asked_for) {
    ++asked;
    request = asked_for;
    return answer;
  });

  // Backing out of the dialog writes nothing.
  CHECK(session.save_as({.extension = ".fui"}).is_cancelled());
  CHECK(asked == 1);
  CHECK(request.stem == "lead");
  CHECK(request.extension == ".fui");
  CHECK(request.start_directory == env.preferences.last_save_directory());
  CHECK(!request.formats.empty());
  CHECK(session.is_modified());

  answer = {patches::SavePathAnswer::Status::Failed, {}};
  CHECK(session.save_current_patch().is_error());
  CHECK(session.is_modified());

  // A name without a format takes the one that was offered, and the patch is
  // named for its file.
  answer = {patches::SavePathAnswer::Status::Chosen, target / "bass"};
  const auto result = session.save_as({.extension = ".dmp"});
  CHECK(result.is_success());
  CHECK(result.path == target / "bass.dmp");
  CHECK(fs::exists(target / "bass.dmp"));
  CHECK(!session.is_modified());
  CHECK(session.current_patch().name == "bass");
  CHECK(env.preferences.last_save_directory() == target);
  const auto saved = formats::load_patch_from_file(target / "bass.dmp");
  CHECK(saved.status == formats::PatchLoadStatus::Success);
  CHECK(saved.patches[0].instrument.feedback == 3);

  // The file is now the patch's own, so the next save does not ask.
  session.current_patch().instrument.feedback = 5;
  CHECK(session.save_current_patch().is_success());
  CHECK(asked == 3);
}

/// The copy is the entry the browser lists it as, with the rating of the
/// patch it was opened from, in a bank or package too.
TEST_CASE("save as selects what it wrote") {
  for (const std::string extension : {".tfi", ".mml", ".ginpkg"}) {
    LaunchedEnvironment env;
    auto &session = env.session;
    add_patch(env.folder / "lead.dmp", 4);
    session.repository().refresh();
    CHECK(session.repository().update_patch_metadata(
        env.relative(env.folder / "lead.dmp"), {.star_rating = 4}));
    session.repository().refresh();
    CHECK(session.open_or_activate(env.entry_at(env.folder / "lead.dmp"),
                                   /*pinned=*/true));

    const auto saved =
        session.save_as({.extension = extension, .stem = "copy"});
    CHECK(saved.is_success());
    auto listed = env.entry_at(saved.path);
    if (listed.is_directory) {
      CHECK(listed.children.size() == 1);
      listed = patches::PatchEntry(listed.children.front());
    }
    CHECK(patch_label(session) == listed.relative_path);
    CHECK(listed.metadata.has_value());
    CHECK(listed.metadata->star_rating == 4);
    const auto open = session.active_document_id();
    CHECK(session.open_or_activate(listed, /*pinned=*/true) == open);
  }
}

TEST_CASE("save as copies the rating of the instrument, not of its bank") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto bank = env.folder / "bank.mml";
  CHECK(formats::write_patch(make_patch(3), bank));
  const auto text = read_text(bank);
  auto second = text;
  second.replace(second.find("@1"), 2, "@2");
  write_text(bank, text + second);
  session.repository().refresh();
  const auto instruments = env.entry_at(bank).children;
  CHECK(instruments.size() == 2);
  CHECK(session.set_entry_rating(instruments[1], 4));

  CHECK(session.open_or_activate(env.entry_at(bank).children[1], true));
  const auto saved = session.save_as({.extension = ".dmp", .stem = "copy"});
  CHECK(saved.is_success());
  const auto copy = env.entry_at(saved.path);
  CHECK(copy.metadata.has_value());
  CHECK(copy.metadata->star_rating == 4);
}

TEST_CASE("save as with no one to ask writes into the workspace") {
  BrowserFixture env;
  auto &session = env.session;
  session.open_document(make_patch(4), {});
  session.current_patch().instrument.feedback = 3;

  // A name already taken is not overwritten unasked.
  session.current_patch().name = "lead";
  CHECK(session.save_current_patch().is_duplicated());
  CHECK(session.is_modified());

  session.current_patch().name = "solo";
  const auto result = session.save_current_patch();
  CHECK(result.is_success());
  CHECK(result.path.filename() == "solo.dmp");
  CHECK(result.path.parent_path() == env.folder);
  CHECK(!session.is_modified());
}

TEST_CASE("failed in place save preserves edits and the clean snapshot") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto blocker = env.root / "blocker";
  write_text(blocker, "not a directory");
  session.open_or_activate_patch(make_patch(2), blocker / "bass.dmp",
                                 /*pinned=*/false);
  const auto clean = session.capture_snapshot();
  session.current_patch().instrument.feedback = 6;
  const auto edited = session.capture_snapshot();
  const auto result = session.save_current_patch();
  CHECK(result.is_error());
  CHECK(!result.error_message.empty());
  CHECK(session.capture_snapshot() == edited);
  CHECK(session.is_modified());
  session.restore_snapshot(clean);
  CHECK(session.capture_snapshot() == clean);
  CHECK(!session.is_modified());
}

TEST_CASE("restore skips unreadable records and keeps only one preview") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto first = env.root / "first.dmp";
  const auto second = env.root / "second.dmp";
  const auto invalid = env.root / "invalid.dmp";
  add_patch(first, 2);
  add_patch(second, 4);
  write_text(invalid, "not a patch");
  env.preferences.set_open_patches(
      {{"missing-relative.dmp", true},
       {invalid.generic_string(), true},
       {first.generic_string(), false},
       {second.generic_string(), false},
       {(env.root / "gone.dmp").generic_string(), true}},
      4);
  const auto initial = session.active_document_id();
  CHECK(session.restore_open_documents());
  CHECK(session.documents().size() == 2);
  CHECK(!session.find_document(initial));
  const auto &a = *session.documents()[0];
  const auto &b = *session.documents()[1];
  CHECK(a.patch().instrument.algorithm == 2);
  CHECK(b.patch().instrument.algorithm == 4);
  CHECK(!a.pinned());
  CHECK(b.pinned());
  CHECK(session.active_document_id() == a.id());
  CHECK(preview_of(session) == a.id());
  CHECK(env.preferences.last_patch_path() == file_label(session, a));
}

TEST_CASE("invalid document ids do not replace the active patch") {
  LaunchedEnvironment env;
  auto &session = env.session;
  session.current_patch().instrument.feedback = 3;
  const auto snapshot = session.capture_snapshot();
  const auto unknown = session.active_document_id() + 100;
  CHECK(!session.pin(unknown));
  session.accept_disk_version(unknown, make_patch(5), true);
  session.restore_snapshot(unknown, snapshot);
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.documents().size() == 1);
  CHECK(session.is_modified());
}

TEST_CASE("metadata is rejected for directories and unknown entries") {
  LaunchedEnvironment env;
  auto &session = env.session;
  patches::PatchEntry directory;
  directory.is_directory = true;
  directory.full_path = env.folder;
  patches::PatchEntry missing;
  missing.full_path = env.root / "missing.dmp";
  missing.relative_path = "unknown/missing.dmp";
  const auto snapshot = session.capture_snapshot();
  for (const auto &entry : {directory, missing}) {
    CHECK(!session.set_entry_rating(entry, 3));
    CHECK(!session.set_entry_icon(entry, "Bass"));
  }
  CHECK(session.capture_snapshot() == snapshot);
}

} // namespace

TEST_CASE("find document with sound") {
  LaunchedEnvironment env;
  auto &session = env.session;
  const auto second = session.open_document(make_patch(5), {});
  const auto third = session.open_document(make_patch(6), {});

  CHECK(session.find_document_with_sound(make_patch(6)) == third);
  CHECK(session.find_document_with_sound(make_patch(5)) == second);
  CHECK(!session.find_document_with_sound(make_patch(7)));

  // An edit changes what the document plays.
  session.find_document(third)->patch().instrument.feedback = 4;
  CHECK(!session.find_document_with_sound(make_patch(6)));

  // The active document wins when two play alike.
  const auto twin = session.open_document(make_patch(5), {});
  session.activate(twin);
  CHECK(session.find_document_with_sound(make_patch(5)) == twin);
}
