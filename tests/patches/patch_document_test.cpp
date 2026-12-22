#include "audio/audio_manager.hpp"
#include "audio/audio_transport.hpp"
#include "patches/background_folder_scan.hpp"
#include "patches/chosen_workspace_folder.hpp"
#include "patches/patch_session.hpp"
#include "patches/patch_write.hpp"
#include "platform/std_file_system.hpp"
#include "preferences/preference_manager.hpp"
#include "support/test.hpp"
#include "system/path_service.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fs = std::filesystem;

namespace {

/// Opens and accepts commands; nothing is ever rendered.
class SilentTransport final : public AudioTransport {
public:
  bool start(std::uint32_t, RenderCallback callback) override {
    callback_ = std::move(callback);
    active_ = true;
    return true;
  }
  void stop() override {
    active_ = false;
    callback_ = {};
  }
  bool is_active() const override { return active_; }

private:
  RenderCallback callback_;
  bool active_ = false;
};

struct TestEnvironment {
  fs::path root;
  fs::path patches_folder;
  platform::StdFileSystem file_system;
  megatoy::system::PathService directories;
  PreferenceManager preferences;
  AudioManager audio;
  patches::PatchSession session;

  static fs::path make_root() {
    auto path = fs::temp_directory_path() / "megatoy_patch_document_tests";
    fs::remove_all(path);
    fs::create_directories(path / "config");
    fs::create_directories(path / "patches");
    return fs::weakly_canonical(path);
  }

  TestEnvironment()
      : root(make_root()), patches_folder(root / "patches"), file_system(),
        directories(file_system, root / "config"), preferences(directories),
        audio(std::make_unique<SilentTransport>()),
        session(directories, preferences, audio) {
    preferences.add_workspace_folder(patches_folder);
    session.sync_workspace();
    session.initialize_patch_defaults();
  }

  ~TestEnvironment() { fs::remove_all(root); }

  patches::PatchEntry entry_at(const fs::path &path) const {
    const auto *found = find(session.repository().tree(), path);
    CHECK(found != nullptr);
    return *found;
  }

  std::string relative(const fs::path &path) const {
    return session.repository().to_relative_path(path).generic_string();
  }

private:
  static const patches::PatchEntry *
  find(const std::vector<patches::PatchEntry> &entries, const fs::path &path) {
    for (const auto &entry : entries) {
      if (entry.full_path == path) {
        return &entry;
      }
      if (const auto *found = find(entry.children, path)) {
        return found;
      }
    }
    return nullptr;
  }
};

ym2612::Patch make_patch(int algorithm) {
  ym2612::Patch patch;
  patch.instrument.algorithm =
      static_cast<decltype(patch.instrument.algorithm)>(algorithm);
  return patch;
}

TEST_CASE("open activate close") {
  TestEnvironment env;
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
  const auto fifth = session.open_default_document();
  CHECK(fifth != first);
  CHECK(fifth != second);
  CHECK(fifth != third);
  CHECK(fifth != fourth);
  CHECK(session.find_document(fifth)->id() == fifth);
  CHECK(session.find_document(fifth)->pinned());
  const auto preview = session.open_document(make_patch(5), {}, {}, false);
  CHECK(!session.find_document(preview)->pinned());
}

TEST_CASE("last default document cannot close") {
  TestEnvironment env;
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
  TestEnvironment env;
  auto &session = env.session;
  CHECK(env.audio.initialize(44100));
  session.current_patch() = make_patch(1);
  CHECK(session.apply_patch_to_audio_if_changed());
  CHECK(!session.apply_patch_to_audio_if_changed());

  const auto other = session.open_document(make_patch(6), {});
  CHECK(!session.apply_patch_to_audio_if_changed());
  CHECK(session.activate(other));
  CHECK(session.apply_patch_to_audio_if_changed());
  CHECK(!session.apply_patch_to_audio_if_changed());
  env.audio.shutdown();
}

TEST_CASE("find by selection path") {
  TestEnvironment env;
  auto &session = env.session;
  const auto warm = env.patches_folder / "warm.dmp";
  const auto cold = env.patches_folder / "cold.dmp";
  CHECK(patches::write_patch(make_patch(1), warm));
  CHECK(patches::write_patch(make_patch(2), cold));
  session.repository().refresh();

  const auto warm_id = session.open_entry(env.entry_at(warm));
  CHECK(warm_id.has_value());
  CHECK(session.find_document(*warm_id)->path() == env.relative(warm));
  CHECK(session.find_document(*warm_id)->patch().name == "warm");
  CHECK(!session.find_document(*warm_id)->is_modified());

  CHECK(session.find_document_by_selection_path(env.relative(warm)) == warm_id);
  CHECK(session.find_document_by_selection_path(warm) == warm_id);
  CHECK(!session.find_document_by_selection_path(env.relative(cold)));
  CHECK(!session.find_document_by_selection_path({}));

  // A fresh document without a file matches nothing either.
  session.open_document(make_patch(3), {});
  CHECK(!session.find_document_by_selection_path({}));
}

TEST_CASE("modified per document") {
  TestEnvironment env;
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

  session.mark_as_clean();
  CHECK(session.modified_document_count() == 1);
  session.mark_all_clean();
  CHECK(session.modified_document_count() == 0);
}

TEST_CASE("rename and move follow inactive documents") {
  TestEnvironment env;
  auto &session = env.session;
  const auto pads = env.patches_folder / "pads";
  const auto shelf = env.patches_folder / "shelf";
  fs::create_directories(pads);
  fs::create_directories(shelf);
  CHECK(patches::write_patch(make_patch(1), pads / "warm.dmp"));
  CHECK(patches::write_patch(make_patch(2), shelf / "filler.dmp"));
  CHECK(patches::write_patch(make_patch(3), env.patches_folder / "lead.dmp"));
  session.repository().refresh();

  // The active document is somewhere else entirely.
  CHECK(session.load_patch_from_entry(
      env.entry_at(env.patches_folder / "lead.dmp")));
  const auto active_path = session.current_patch_path();
  CHECK(env.preferences.last_patch_path() == active_path);

  const auto warm = session.open_entry(env.entry_at(pads / "warm.dmp"));
  CHECK(warm.has_value());

  CHECK(session.rename_patch(env.entry_at(pads), "warm pads"));
  const auto renamed = env.patches_folder / "warm pads" / "warm.dmp";
  CHECK(session.find_document(*warm)->path() == env.relative(renamed));
  CHECK(session.find_document(*warm)->selection_path() ==
        env.relative(renamed));
  CHECK(session.current_patch_path() == active_path);
  // The remembered path belongs to the active document.
  CHECK(env.preferences.last_patch_path() == active_path);

  CHECK(session.move_patch(env.entry_at(env.patches_folder / "warm pads"),
                           env.entry_at(shelf)));
  const auto moved = shelf / "warm pads" / "warm.dmp";
  CHECK(fs::exists(moved));
  CHECK(session.find_document(*warm)->path() == env.relative(moved));
  CHECK(session.current_patch_path() == active_path);
  CHECK(env.preferences.last_patch_path() == active_path);

  // Renaming the file itself renames the patch in that document only.
  CHECK(session.rename_patch(env.entry_at(moved), "warmer"));
  const auto warmer = shelf / "warm pads" / "warmer.dmp";
  CHECK(session.find_document(*warm)->path() == env.relative(warmer));
  CHECK(session.find_document(*warm)->patch().name == "warmer");
  CHECK(!session.find_document(*warm)->is_modified());
  CHECK(session.current_patch().name == "lead");

  // A package opens like a folder in the browser and is a file all the same.
  CHECK(patches::write_patch(make_patch(5), shelf / "drums.ginpkg"));
  session.repository().refresh();
  const auto drums = env.entry_at(shelf / "drums.ginpkg");
  const auto latest = session.open_entry(drums.children.front());
  CHECK(latest.has_value());
  CHECK(session.rename_patch(drums, "kit"));
  const auto kit = shelf / "kit.ginpkg";
  CHECK(fs::exists(kit));
  CHECK(session.find_document(*latest)->path() == env.relative(kit));
  CHECK(session.find_document(*latest)->selection_path() ==
        env.relative(kit) + "/latest");
}

TEST_CASE("delete clears every document showing it") {
  TestEnvironment env;
  auto &session = env.session;
  const auto doomed = env.patches_folder / "doomed.dmp";
  const auto kept = env.patches_folder / "kept.dmp";
  CHECK(patches::write_patch(make_patch(1), doomed));
  CHECK(patches::write_patch(make_patch(2), kept));
  session.repository().refresh();

  CHECK(session.load_patch_from_entry(env.entry_at(kept)));
  const auto inactive = session.open_entry(env.entry_at(doomed));
  CHECK(inactive.has_value());

  CHECK(session.delete_patch(env.entry_at(doomed)));
  CHECK(!fs::exists(doomed));
  CHECK(session.find_document(*inactive)->path().empty());
  CHECK(session.find_document(*inactive)->selection_path().empty());
  CHECK(session.current_patch_path() == env.relative(kept));
  CHECK(env.preferences.last_patch_path() == env.relative(kept));

  // The active document's own file: it and the preference both let go.
  CHECK(session.delete_patch(env.entry_at(kept)));
  CHECK(session.current_patch_path().empty());
  CHECK(env.preferences.last_patch_path().empty());
}

TEST_CASE("workspace relabel follows inactive documents") {
  TestEnvironment env;
  auto &session = env.session;
  const auto other_input = env.root / "other" / "patches";
  fs::create_directories(other_input);
  const auto other = fs::weakly_canonical(other_input);
  CHECK(env.preferences.add_workspace_folder(other));
  session.sync_workspace();

  const auto saved = other / "same.dmp";
  CHECK(patches::write_patch(make_patch(4), saved));
  session.repository().refresh();
  const auto inactive = session.open_entry(env.entry_at(saved));
  CHECK(inactive.has_value());
  const auto before = session.find_document(*inactive)->path();

  CHECK(env.preferences.remove_workspace_folder(env.patches_folder));
  session.sync_workspace();
  const auto after = session.find_document(*inactive)->path();
  CHECK(after != before);
  CHECK(!after.empty());
  CHECK(session.repository().to_absolute_path(after) == saved);
}

TEST_CASE("snapshot per document") {
  TestEnvironment env;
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

struct BrowserFixture {
  TestEnvironment env;
  fs::path warm;
  fs::path cold;
  fs::path lead;

  BrowserFixture() {
    warm = env.patches_folder / "warm.dmp";
    cold = env.patches_folder / "cold.dmp";
    lead = env.patches_folder / "lead.dmp";
    CHECK(patches::write_patch(make_patch(1), warm));
    CHECK(patches::write_patch(make_patch(2), cold));
    CHECK(patches::write_patch(make_patch(3), lead));
    env.session.repository().refresh();
  }
};

TEST_CASE("preview is reused") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto preview = session.active_document_id();

  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), false);
  CHECK(warm == preview);
  CHECK(session.documents().size() == 1);
  CHECK(session.active_document_id() == preview);
  CHECK(session.current_patch_path() == env.relative(fixture.warm));
  CHECK(session.current_patch().instrument.algorithm == 1);
  CHECK(!session.active_document().pinned());
  CHECK(env.preferences.last_patch_path() == env.relative(fixture.warm));

  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), false);
  CHECK(cold == preview);
  CHECK(session.documents().size() == 1);
  CHECK(session.current_patch_path() == env.relative(fixture.cold));
  CHECK(session.active_document().selection_path() ==
        env.relative(fixture.cold));
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(!session.is_modified());
  CHECK(session.preview_document_id() == preview);
}

TEST_CASE("open beside preview") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), false);
  CHECK(warm.has_value());

  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), true,
                                             /*reuse_preview=*/false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.active_document_id() == *cold);
  CHECK(session.find_document(*cold)->pinned());
  CHECK(session.preview_document_id() == warm);
  CHECK(session.find_document(*warm)->path() == env.relative(fixture.warm));
}

/// Write `patch` over `path` as another program would, later than before.
void write_outside(const ym2612::Patch &patch, const fs::path &path) {
  const auto before = fs::last_write_time(path);
  CHECK(patches::write_patch(patch, path));
  fs::last_write_time(path, before + std::chrono::seconds(2));
}

TEST_CASE("outside write is reported once") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
  CHECK(warm.has_value());
  CHECK(session.take_disk_versions().empty());

  write_outside(make_patch(5), fixture.warm);
  session.repository().refresh();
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
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  CHECK(session.open_or_activate(env.entry_at(fixture.warm), true));
  session.current_patch().instrument.algorithm = 4;
  CHECK(session.save_current_patch().is_success());
  session.repository().refresh();
  CHECK(session.take_disk_versions().empty());
}

TEST_CASE("keeping edits over an outside write") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
  session.current_patch().instrument.algorithm = 6;

  write_outside(make_patch(5), fixture.warm);
  session.repository().refresh();
  const auto versions = session.take_disk_versions();
  CHECK(versions.size() == 1);

  session.accept_disk_version(*warm, versions.front().patch, false);
  const auto *document = session.find_document(*warm);
  CHECK(document->patch().instrument.algorithm == 6);
  CHECK(document->original_patch().instrument.algorithm == 5);
  CHECK(document->is_modified());
  CHECK(session.take_disk_versions().empty());
}

TEST_CASE("rating and icon are kept with the entry") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  CHECK(session.set_entry_rating(env.entry_at(fixture.warm), 4));
  CHECK(session.set_entry_icon(env.entry_at(fixture.warm), "pad"));

  const auto entry = env.entry_at(fixture.warm);
  CHECK(entry.metadata.has_value());
  CHECK(entry.metadata->star_rating == 4);
  CHECK(entry.metadata->icon == "pad");

  CHECK(session.set_entry_rating(env.entry_at(fixture.warm), 0));
  CHECK(env.entry_at(fixture.warm).metadata->star_rating == 0);
  CHECK(env.entry_at(fixture.warm).metadata->icon == "pad");
}

TEST_CASE("a nested folder is folded into the outer one") {
  TestEnvironment env;
  auto &session = env.session;
  const auto bass = env.patches_folder / "bass";
  fs::create_directories(bass);
  const auto lead = bass / "lead.dmp";
  CHECK(patches::write_patch(make_patch(3), lead));

  // Only the inner folder at first, with a rating and an open document.
  env.preferences.workspace().set_paths({bass});
  session.sync_workspace();
  CHECK(session.set_entry_rating(env.entry_at(lead), 4));
  const auto opened = session.open_or_activate(env.entry_at(lead), true);
  CHECK(opened.has_value());
  session.remember_open_documents();
  const auto inner_path = session.find_document(*opened)->path();

  // Saved like this before nesting was turned away: the outer one beside it.
  env.preferences.workspace().set_paths({bass, env.patches_folder});
  session.sync_workspace();

  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(env.preferences.workspace().folders().front().path ==
        env.patches_folder);
  const auto *document = session.find_document(*opened);
  CHECK(document->path() != inner_path);
  CHECK(session.repository().to_absolute_path(document->path()) == lead);
  CHECK(session.repository().to_absolute_path(document->selection_path()) ==
        lead);
  CHECK(env.preferences.open_patches().size() == 1);
  CHECK(env.preferences.open_patches().front().path == document->path());
  const auto entry = env.entry_at(lead);
  CHECK(entry.metadata.has_value());
  CHECK(entry.metadata->star_rating == 4);

  // Opening it again finds the same document.
  CHECK(session.open_or_activate(env.entry_at(lead), true) == opened);
  CHECK(session.find_document_by_selection_path(lead) == opened);
}

TEST_CASE("nesting saved earlier is folded when a session starts") {
  TestEnvironment env;
  const auto bass = env.patches_folder / "bass";
  fs::create_directories(bass);
  const auto lead = bass / "lead.dmp";
  CHECK(patches::write_patch(make_patch(3), lead));
  env.preferences.workspace().set_paths({bass});
  env.session.sync_workspace();
  CHECK(env.session.set_entry_rating(env.entry_at(lead), 2));

  env.preferences.workspace().set_paths({bass, env.patches_folder});
  patches::PatchSession started(env.directories, env.preferences, env.audio);
  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(env.preferences.workspace().folders().front().path ==
        env.patches_folder);
  const auto *entry = started.find_entry(
      started.repository().to_relative_path(lead).generic_string());
  CHECK(entry != nullptr);
  CHECK(entry->metadata.has_value());
  CHECK(entry->metadata->star_rating == 2);
}

TEST_CASE("adding a chosen folder asks before merging") {
  TestEnvironment env;
  const auto bass = env.patches_folder / "bass";
  fs::create_directories(bass);
  env.preferences.workspace().set_paths({bass});

  int asked = 0;
  std::string message;
  const auto confirm = [&](const std::string &text, std::function<void()>) {
    ++asked;
    message = text;
  };
  patches::add_chosen_workspace_folder(env.preferences, env.patches_folder, {},
                                       confirm);
  CHECK(asked == 1);
  CHECK(message.find("\"bass\"") != std::string::npos);
  // Nothing changes until the answer.
  CHECK(env.preferences.workspace().paths() == std::vector<fs::path>{bass});

  // A folder inside one already there is turned away without asking.
  env.preferences.workspace().set_paths({env.patches_folder});
  patches::add_chosen_workspace_folder(env.preferences, bass, {}, confirm);
  CHECK(asked == 1);
  CHECK(env.preferences.workspace().paths() ==
        std::vector<fs::path>{env.patches_folder});
}

TEST_CASE("a chosen folder joins once its scan is done") {
  TestEnvironment env;
  const auto bass = env.patches_folder / "bass";
  fs::create_directories(bass);
  env.preferences.workspace().set_paths({bass});

  std::function<void()> proceed;
  int changed = 0;
  patches::add_chosen_workspace_folder(
      env.preferences, env.patches_folder, [&changed]() { ++changed; },
      [&proceed](const std::string &, std::function<void()> agreed) {
        proceed = std::move(agreed);
      });
  CHECK(static_cast<bool>(proceed));
  proceed();
  CHECK(changed == 0);
  CHECK(env.preferences.workspace().paths() == std::vector<fs::path>{bass});

  namespace scan = patches::background_folder_scan;
  while (scan::status().active) {
    scan::poll_completion();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  CHECK(changed == 1);
  CHECK(env.preferences.workspace().paths() ==
        (std::vector<fs::path>{bass, env.patches_folder}));
}

TEST_CASE("display path tells same named folders apart") {
  TestEnvironment env;
  auto &session = env.session;
  const auto other = env.root / "elsewhere" / "patches";
  fs::create_directories(other);
  const auto file = other / "lead.dmp";
  CHECK(patches::write_patch(make_patch(3), file));
  env.preferences.workspace().set_paths({env.patches_folder, other});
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
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
  CHECK(warm.has_value());
  CHECK(session.find_document(*warm)->pinned());
  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.active_document_id() == *cold);

  CHECK(session.open_or_activate(env.entry_at(fixture.warm), false) == warm);
  CHECK(session.active_document_id() == *warm);
  CHECK(session.documents().size() == 2);
  // The preview stays where it is.
  CHECK(session.preview_document_id() == cold);
  CHECK(session.find_document(*cold)->path() == env.relative(fixture.cold));
}

TEST_CASE("modified preview is kept") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), false);
  CHECK(warm.has_value());
  session.current_patch().instrument.feedback = 6;

  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(session.documents().size() == 2);
  CHECK(session.find_document(*warm)->pinned());
  CHECK(session.find_document(*warm)->is_modified());
  CHECK(session.find_document(*warm)->path() == env.relative(fixture.warm));
  CHECK(!session.find_document(*cold)->pinned());
  CHECK(session.active_document_id() == *cold);
  CHECK(session.preview_document_id() == cold);
}

TEST_CASE("pinning") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;

  // A double click opens and keeps it at once.
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
  CHECK(warm.has_value());
  CHECK(session.find_document(*warm)->pinned());
  CHECK(!session.preview_document_id());

  // A single click and then a double click on the same entry.
  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), false);
  CHECK(cold.has_value());
  CHECK(*cold != *warm);
  CHECK(!session.find_document(*cold)->pinned());
  CHECK(session.open_or_activate(env.entry_at(fixture.cold), true) == cold);
  CHECK(session.find_document(*cold)->pinned());
  CHECK(session.documents().size() == 2);

  const auto lead = session.open_or_activate(env.entry_at(fixture.lead), false);
  CHECK(lead.has_value());
  CHECK(*lead != *cold);
  CHECK(*lead != *warm);
  CHECK(session.documents().size() == 3);
  CHECK(session.pin(*lead));
  CHECK(!session.pin(9999));
  CHECK(!session.preview_document_id());

  // Only one preview at a time: the next one opens beside the kept ones and
  // then keeps being reused.
  const auto again =
      session.open_or_activate(env.entry_at(fixture.warm), false);
  CHECK(again == warm);
  CHECK(!session.preview_document_id());
  session.close_document(*warm);
  const auto preview =
      session.open_or_activate(env.entry_at(fixture.warm), false);
  CHECK(preview.has_value());
  const auto reused = session.open_or_activate(
      env.entry_at(env.patches_folder / "cold.dmp"), false);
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
  CHECK(!session.preview_document_id());
}

TEST_CASE("closing the last leaves a default preview") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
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
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto outside = env.root / "dropped.dmp";
  CHECK(patches::write_patch(make_patch(5), outside));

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
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  fs::create_directories(outside.parent_path());
  CHECK(patches::write_patch(make_patch(5), outside));

  const auto id = session.open_or_activate_patch(make_patch(5), outside, true);
  CHECK(session.can_save_in_place());
  CHECK(session.current_patch_is_user_patch());
  CHECK(session.writable_source_folder() == outside.parent_path());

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
  CHECK(session.current_patch_path() == outside.generic_string());
  CHECK(session.current_patch().instrument.algorithm == 2);
  CHECK(session.can_save_in_place());
}

TEST_CASE("a file outside the workspace reports outside writes") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  fs::create_directories(outside.parent_path());
  CHECK(patches::write_patch(make_patch(5), outside));
  const auto id = session.open_or_activate_patch(
      formats::load_patch_from_file(outside).patches[0], outside, true);
  CHECK(!session.outside_file_changed());
  CHECK(session.take_disk_versions().empty());

  write_outside(make_patch(6), outside);
  CHECK(session.outside_file_changed());
  const auto versions = session.take_disk_versions();
  CHECK(versions.size() == 1);
  CHECK(versions.front().document == id);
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
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto outside = env.root / "desktop" / "dropped.dmp";
  fs::create_directories(outside.parent_path());
  CHECK(patches::write_patch(make_patch(5), outside));
  session.open_or_activate_patch(
      formats::load_patch_from_file(outside).patches[0], outside, true);
  CHECK(session.current_patch_path() == outside.generic_string());
  session.sync_workspace();
  CHECK(session.current_patch_path() == outside.generic_string());
  CHECK(session.can_save_in_place());

  // Folding nested folders is a sync too, and it renames what is open.
  session.remember_open_documents();
  const auto bass = env.patches_folder / "bass";
  fs::create_directories(bass);
  env.preferences.workspace().set_paths({bass, env.patches_folder});
  session.sync_workspace();
  CHECK(env.preferences.workspace().folders().size() == 1);
  CHECK(session.current_patch_path() == outside.generic_string());
  CHECK(env.preferences.open_patches().size() == 1);
  CHECK(env.preferences.open_patches().front().path ==
        outside.generic_string());
}

TEST_CASE("an open package version survives a sync") {
  TestEnvironment env;
  auto &session = env.session;
  const auto package = env.patches_folder / "lead.ginpkg";
  CHECK(patches::write_patch(make_patch(3), package));
  session.open_document(make_patch(3), package);
  auto &document = *session.documents().back();
  CHECK(document.selection_path().ends_with("/latest"));
  CHECK(session.activate(document.id()));
  session.set_current_patch_selection_path(env.relative(package) + "/older");
  const auto file_identity = document.path();

  session.sync_workspace();
  CHECK(document.path() == file_identity);
  CHECK(document.selection_path() == env.relative(package) + "/older");

  // A new label for its folder is followed too.
  const auto other = env.root / "elsewhere" / "patches";
  fs::create_directories(other);
  env.preferences.workspace().set_paths({other, env.patches_folder});
  session.sync_workspace();
  CHECK(document.path() == env.relative(package));
  CHECK(document.path() != file_identity);
  CHECK(document.selection_path() == env.relative(package) + "/older");
}

TEST_CASE("presets and untitled do not save in place") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto preset =
      env.directories.paths().builtin_presets_root / "init.dmp";
  session.open_or_activate_patch(make_patch(5), preset, true);
  CHECK(!session.can_save_in_place());

  session.open_new_document();
  CHECK(!session.can_save_in_place());
}

TEST_CASE("new patch opens pinned") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto before = session.documents().size();
  const auto result =
      session.create_patch_in(env.patches_folder, "fresh", ".dmp");
  CHECK(result.is_success());
  CHECK(session.current_patch_path() ==
        env.relative(env.patches_folder / "fresh.dmp"));
  CHECK(session.active_document().pinned());
  // The unedited preview the session started with was taken over.
  CHECK(session.documents().size() == before);
}

TEST_CASE("new document is untitled") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto before = session.documents().size();
  const auto id = session.open_new_document();
  CHECK(session.active_document_id() == id);
  CHECK(session.active_document().pinned());
  CHECK(session.current_patch_path().empty());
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

TEST_CASE("open documents round trip") {
  BrowserFixture fixture;
  auto &env = fixture.env;
  auto &session = env.session;
  const auto warm = session.open_or_activate(env.entry_at(fixture.warm), true);
  const auto cold = session.open_or_activate(env.entry_at(fixture.cold), true);
  const auto lead = session.open_or_activate(env.entry_at(fixture.lead), false);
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
  AudioManager audio(std::make_unique<SilentTransport>());
  patches::PatchSession restored(env.directories, preferences, audio);
  restored.sync_workspace();
  restored.initialize_patch_defaults();
  CHECK(restored.restore_open_documents());

  const auto &documents = restored.documents();
  CHECK(documents.size() == 3);
  CHECK(documents[0]->path() == env.relative(fixture.warm));
  CHECK(documents[1]->path() == env.relative(fixture.cold));
  CHECK(documents[2]->path() == env.relative(fixture.lead));
  CHECK(documents[0]->pinned());
  CHECK(documents[1]->pinned());
  CHECK(!documents[2]->pinned());
  CHECK(restored.active_document_id() == documents[1]->id());
  CHECK(restored.modified_document_count() == 0);
  CHECK(restored.current_patch().instrument.feedback ==
        make_patch(2).instrument.feedback);
  CHECK(preferences.last_patch_path() == env.relative(fixture.cold));

  // A file that is gone is skipped.
  fs::remove(fixture.warm);
  restored.repository().refresh();
  AudioManager audio_again(std::make_unique<SilentTransport>());
  patches::PatchSession again(env.directories, preferences, audio_again);
  again.sync_workspace();
  CHECK(again.restore_open_documents());
  CHECK(again.documents().size() == 2);
  CHECK(again.current_patch_path() == env.relative(fixture.cold));
}

TEST_CASE("nothing to restore") {
  TestEnvironment env;
  CHECK(!env.session.restore_open_documents());
  CHECK(env.session.documents().size() == 1);
}

TEST_CASE("failed loads preserve unsaved contents and paths") {
  TestEnvironment env;
  auto &session = env.session;
  session.set_current_patch(make_patch(2), env.patches_folder / "original.dmp");
  session.current_patch().instrument.feedback = 5;
  const auto snapshot = session.capture_snapshot();
  const auto active = session.active_document_id();
  const auto remembered = env.preferences.last_patch_path();
  patches::PatchEntry missing;
  missing.full_path = env.patches_folder / "missing.dmp";
  missing.relative_path = env.relative(missing.full_path);
  CHECK(!session.open_entry(missing));
  CHECK(!session.open_or_activate(missing, false));
  CHECK(!session.load_patch_from_entry(missing));
  CHECK(!session.open_path(env.patches_folder / "missing.dmp", true));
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
  TestEnvironment env;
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
    CHECK(session.create_patch_in(env.patches_folder, stem, ".dmp").is_error());
    CHECK(session.create_folder_in(env.patches_folder, stem).is_error());
  }
  const auto existing = env.patches_folder / "existing.dmp";
  CHECK(patches::write_patch(make_patch(3), existing));
  CHECK(session.create_patch_in(env.patches_folder, "existing", ".dmp")
            .is_error());
  CHECK(formats::load_patch_from_file(existing)
            .patches.front()
            .instrument.algorithm == 3);
  CHECK(session.create_patch_in(env.patches_folder, "unsupported", ".unknown")
            .is_error());
  CHECK(!fs::exists(env.patches_folder / "unsupported.unknown"));
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.active_document_id() == active);
  CHECK(session.documents().size() == 1);
}

TEST_CASE("creating a folder keeps edits and lists the folder") {
  TestEnvironment env;
  auto &session = env.session;
  session.current_patch().instrument.feedback = 5;
  const auto snapshot = session.capture_snapshot();
  const auto result =
      session.create_folder_in(env.patches_folder, "Bass patches");
  CHECK(result.is_success());
  CHECK(result.path == env.patches_folder / "Bass patches");
  CHECK(fs::is_directory(result.path));
  CHECK(env.entry_at(result.path).is_directory);
  CHECK(session.capture_snapshot() == snapshot);
  CHECK(session.is_modified());
  CHECK(
      session.create_folder_in(env.patches_folder, "Bass patches").is_error());
  CHECK(session.capture_snapshot() == snapshot);
}

TEST_CASE("save as writes where the prompt answers") {
  BrowserFixture fixture;
  auto &env = fixture.env;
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
  CHECK(session.save_current_patch(".fui").is_cancelled());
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
  const auto result = session.save_current_patch(".dmp");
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
    TestEnvironment env;
    auto &session = env.session;
    CHECK(patches::write_patch(make_patch(4), env.patches_folder / "lead.dmp"));
    session.repository().refresh();
    patches::PatchMetadata metadata;
    metadata.star_rating = 4;
    CHECK(session.repository().update_patch_metadata(
        env.relative(env.patches_folder / "lead.dmp"), metadata));
    session.repository().refresh();
    CHECK(session.open_or_activate(
        env.entry_at(env.patches_folder / "lead.dmp"), /*pinned=*/true));

    const auto saved = session.save_current_patch_as(extension, "copy");
    CHECK(saved.is_success());
    auto listed = env.entry_at(saved.path);
    if (listed.is_directory) {
      CHECK(listed.children.size() == 1);
      listed = patches::PatchEntry(listed.children.front());
    }
    CHECK(session.current_patch_selection_path() == listed.relative_path);
    CHECK(listed.metadata.has_value());
    CHECK(listed.metadata->star_rating == 4);
    const auto open = session.active_document_id();
    CHECK(session.open_or_activate(listed, /*pinned=*/true) == open);
  }
}

TEST_CASE("save as with no one to ask writes into the workspace") {
  BrowserFixture fixture;
  auto &session = fixture.env.session;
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
  CHECK(result.path.parent_path() == fixture.env.patches_folder);
  CHECK(!session.is_modified());
}

TEST_CASE("failed in place save preserves edits and the clean snapshot") {
  TestEnvironment env;
  auto &session = env.session;
  const auto blocker = env.root / "blocker";
  {
    std::ofstream stream(blocker);
    stream << "not a directory";
    CHECK(stream.good());
  }
  session.set_current_patch(make_patch(2), blocker / "bass.dmp");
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
  TestEnvironment env;
  auto &session = env.session;
  const auto first = env.root / "first.dmp";
  const auto second = env.root / "second.dmp";
  const auto invalid = env.root / "invalid.dmp";
  CHECK(patches::write_patch(make_patch(2), first));
  CHECK(patches::write_patch(make_patch(4), second));
  {
    std::ofstream stream(invalid);
    stream << "not a patch";
    CHECK(stream.good());
  }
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
  CHECK(session.preview_document_id() == a.id());
  CHECK(env.preferences.last_patch_path() == a.path());
}

TEST_CASE("invalid document ids do not replace the active patch") {
  TestEnvironment env;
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
  TestEnvironment env;
  auto &session = env.session;
  patches::PatchEntry directory;
  directory.is_directory = true;
  directory.full_path = env.patches_folder;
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
  TestEnvironment env;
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
