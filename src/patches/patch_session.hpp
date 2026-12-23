#pragma once

#include "document_disk_versions.hpp"
#include "formats/patch_registry.hpp"
#include "patch_document.hpp"
#include "patch_repository.hpp"
#include "patches/filename_utils.hpp"
#include "patches/patch_write.hpp"
#include "preferences/preference_manager.hpp"
#include "system/path_service.hpp"
#include "ym2612/note.hpp"
#include "ym2612/patch.hpp"
#include "ym2612/playback.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class AudioManager;

namespace patches {

class PersistentParseCache;

struct SaveResult {
  enum class Status {
    Success,
    Cancelled,
    Error,
    Duplicated,
  };

  Status status;
  std::filesystem::path path;
  std::string error_message;

  static SaveResult success(const std::filesystem::path &exported_path) {
    return {Status::Success, exported_path, ""};
  }
  static SaveResult cancelled() { return {Status::Cancelled, {}, ""}; }
  static SaveResult error(const std::string &message) {
    return {Status::Error, {}, message};
  }
  static SaveResult duplicated() { return {Status::Duplicated, {}, ""}; }

  bool is_success() const { return status == Status::Success; }
  bool is_cancelled() const { return status == Status::Cancelled; }
  bool is_error() const { return status == Status::Error; }
  bool is_duplicated() const { return status == Status::Duplicated; }
};

struct SaveAsRequest {
  /// The workspace folder to write into. Empty asks the prompt, or without
  /// one takes the default folder.
  std::filesystem::path folder;
  std::string extension = ".dmp";
  /// The patch's own name when empty.
  std::string stem;
  bool overwrite = false;
};

/// The open documents and the files behind them. There is always at least one
/// document; the active one plays, and calls that name none act on it.
class PatchSession {
public:
  PatchSession(megatoy::system::PathService &directories,
               PreferenceManager &preferences, AudioManager &audio,
               PersistentParseCache *persistent_cache = nullptr);

  using PatchSnapshot = PatchDocument::Snapshot;

  /// In the order they were opened.
  const std::vector<std::unique_ptr<PatchDocument>> &documents() const {
    return documents_;
  }
  PatchDocument &active_document() { return *find_document(active_id_); }
  const PatchDocument &active_document() const {
    return *find_document(active_id_);
  }
  DocumentId active_document_id() const { return active_id_; }
  PatchDocument *find_document(DocumentId id);
  const PatchDocument *find_document(DocumentId id) const;
  /// The browser's entry for a repository-relative path: the entry itself,
  /// or failing that the first one read from that file.
  const PatchEntry *find_entry(const std::string &relative_path) const;
  /// The browser's entry for the patch a document holds, if it lists it.
  const PatchEntry *document_entry(const PatchDocument &document) const;
  bool activate(DocumentId id);
  /// Open `patch` without activating it. `selection_path` names the entry
  /// where the source path does not, as for a version inside a package.
  DocumentId open_document(const ym2612::Patch &patch,
                           const std::filesystem::path &source_path,
                           const std::filesystem::path &selection_path = {},
                           bool pinned = true);
  /// An untitled document holding default_patch(), activated and pinned. Like
  /// create_patch_in(), it takes over an unedited preview.
  DocumentId open_new_document();
  /// Activate the document showing `entry`, or open it in the preview; one
  /// with unsaved changes is pinned instead and a new document opens. Without
  /// `reuse_preview` the preview stays. Empty when the entry cannot be read.
  std::optional<DocumentId> open_or_activate(const PatchEntry &entry,
                                             bool pinned,
                                             bool reuse_preview = true);
  /// The same for a patch from outside the browser. A document opened from
  /// that file counts as showing it while its saved sound is the same.
  DocumentId open_or_activate_patch(const ym2612::Patch &patch,
                                    const std::filesystem::path &source_path,
                                    bool pinned);
  /// open_or_activate() for the entry at `path`; empty when none is listed.
  std::optional<DocumentId> open_path(const std::filesystem::path &path,
                                      bool pinned);
  bool pin(DocumentId id);
  /// An open document that plays like `patch`, the active one first.
  std::optional<DocumentId>
  find_document_with_sound(const ym2612::Patch &patch) const;
  using DiskVersion = DocumentDiskVersions::DiskVersion;
  /// The files written outside megatoy that no longer hold their document's
  /// saved contents, each write reported once. A document whose file is gone
  /// counts as modified until it is back.
  std::vector<DiskVersion> take_disk_versions();
  /// Whether a file outside the workspace, where nothing is watched, changed
  /// since take_disk_versions().
  bool outside_file_changed() const;
  /// Whether the browser's tree was read again since then, as it is after
  /// every write of megatoy's own.
  bool tree_read_again() const {
    return repository_->revision() != checked_revision_;
  }
  /// Take `patch` as what the document's file holds, and show it in place of
  /// the contents when `replace`.
  void accept_disk_version(DocumentId id, ym2612::Patch patch, bool replace);
  /// Written to the metadata of the entry's folder; 0 stars for no rating.
  bool set_entry_rating(const PatchEntry &entry, int stars);
  bool set_entry_icon(const PatchEntry &entry, const std::string &icon);
  void pin_modified_documents();
  /// The next document, or failing that the previous one, becomes active.
  /// Closing the last leaves a default one, as a preview.
  bool close_document(DocumentId id);
  /// False for the last document while it holds just the default patch.
  bool can_close_document(DocumentId id) const;
  std::size_t modified_document_count() const;
  void mark_all_clean();

  ym2612::Patch &current_patch() { return active_document().patch(); }
  const ym2612::Patch &current_patch() const {
    return active_document().patch();
  }
  bool is_modified() const { return active_document().is_modified(); }

  /// The file Save targets. The selection path names one browser entry, which
  /// can be a version inside that file.
  const std::string &current_patch_path() const {
    return active_document().path();
  }
  void set_current_patch_path(const std::filesystem::path &path);
  const std::string &current_patch_selection_path() const {
    return active_document().selection_path();
  }

  PatchRepository &repository() { return *repository_; }
  const PatchRepository &repository() const { return *repository_; }

  /// Keep the open documents that have a file for the next launch, without
  /// their unsaved changes.
  void remember_open_documents();
  /// Reopen them, skipping files that are gone. Once any opened, the document
  /// the session started with is closed; false when none did.
  bool restore_open_documents();

  void initialize_patch_defaults();
  /// The built-in presets' init.dmp, or megatoy's own defaults without it.
  ym2612::Patch default_patch() const;
  /// Rebuild the repository if the workspace folder list has changed.
  void sync_workspace();

  /// Load the entry at `relative_path` into the active document.
  bool restore_patch(const std::filesystem::path &relative_path);

  /// How the current patch is played, taken up at the next audio update. It
  /// marks nothing modified and is not part of the history.
  ym2612::PlaybackSettings &playback() { return playback_; }
  const ym2612::PlaybackSettings &playback() const { return playback_; }
  void apply_patch_to_audio();
  bool apply_patch_to_audio_if_changed();

  /// Write back to the source file where can_save_in_place(), else Save As.
  SaveResult save_current_patch();
  using SavePathPrompt = std::function<SavePathAnswer(const SavePathRequest &)>;
  void set_save_path_prompt(SavePathPrompt prompt);
  SaveResult save_as(const SaveAsRequest &request = {});
  bool can_create_patch_in(const std::filesystem::path &folder) const;
  /// Write default_patch() into `folder`, then open it as from the browser.
  SaveResult create_patch_in(const std::filesystem::path &folder,
                             const std::string &stem,
                             std::string_view extension);
  SaveResult create_folder_in(const std::filesystem::path &parent,
                              const std::string &name);
  bool rename_patch(const PatchEntry &entry, const std::string &new_stem);
  /// A document a deletion left without its file, and where it showed it.
  struct DetachedDocument {
    DocumentId id;
    std::string path;
    std::string selection_path;
  };
  /// Every document showing `entry`, or something inside it, becomes an
  /// unsaved patch; those go in `detached` when it is given.
  bool delete_patch(const PatchEntry &entry,
                    std::vector<DetachedDocument> *detached = nullptr);
  /// The same by way of the system's Trash; the result puts it back.
  std::optional<DeletedEntry>
  trash_patch(const PatchEntry &entry,
              std::vector<DetachedDocument> *detached = nullptr);
  /// Give the documents their files again once those are back, unless they
  /// have been saved elsewhere since.
  void reattach(const std::vector<DetachedDocument> &detached);
  /// Remove copies the repository made. Every document showing one that is
  /// gone, or something inside it, becomes an unsaved patch.
  bool remove_copies(const std::vector<std::filesystem::path> &copies);
  bool can_move_patch(const PatchEntry &entry,
                      const PatchEntry &destination) const;
  /// Within one workspace folder. Open documents and a workspace folder at the
  /// moved path follow, as they do when renaming.
  bool move_patch(const PatchEntry &entry, const PatchEntry &destination);
  std::vector<formats::SaveFormatInfo> save_formats() const;

  bool note_on(ym2612::Note note, uint8_t velocity,
               const PreferenceManager::UIPreferences &prefs);

  PatchSnapshot capture_snapshot() const {
    return active_document().capture_snapshot();
  }
  void restore_snapshot(const PatchSnapshot &snapshot) {
    restore_snapshot(active_id_, snapshot);
  }
  /// Nothing happens once the document has been closed.
  void restore_snapshot(DocumentId id, const PatchSnapshot &snapshot);
  /// Puts `patch` in the document, which keeps its file and its name.
  void restore_contents(DocumentId id, ym2612::Patch patch);

  /// Whether Save writes straight back to the document's file. False without
  /// one, in a read-only folder, for the built-in presets and for banks.
  bool can_save_in_place(const PatchDocument &document) const;
  /// The folder of the document's file, in the workspace or outside it, when
  /// it may be written to.
  std::optional<std::filesystem::path>
  writable_source_folder(const PatchDocument &document) const;

private:
  /// Runs `remove`, which takes `entry` off the disk, and detaches the
  /// documents that showed it once it has.
  template <typename Remove>
  auto detaching(const PatchEntry &entry,
                 std::vector<DetachedDocument> *detached, Remove &&remove);
  struct DefaultPatch {
    ym2612::Patch patch;
    /// Empty for megatoy's own defaults.
    std::filesystem::path source;
  };
  DefaultPatch default_patch_source() const;

  bool is_active(const PatchDocument &document) const {
    return document.id() == active_id_;
  }
  std::optional<DocumentId> preview_document_id() const;
  PatchDocument &create_document(bool pinned);
  /// Make the document active and keep it open when `pinned`.
  DocumentId show(PatchDocument &document, bool pinned);
  void set_current_patch(const ym2612::Patch &patch,
                         const std::filesystem::path &source_path);
  /// What set_current_patch() does to the document, short of audio.
  void assign_patch(PatchDocument &document, const ym2612::Patch &patch,
                    const std::filesystem::path &source_path);
  void assign_default_patch(PatchDocument &document);
  /// Note when the document's file was last written, as megatoy read or
  /// saved it.
  void remember_disk_time(const PatchDocument &document) {
    disk_versions_.remember(document);
  }
  /// The current patch as the playback settings play it, which is also what
  /// it is saved as: the settings reach only formats that keep them, such
  /// as MML's comments.
  ym2612::Patch played_patch() const;
  ym2612::Patch written_patch() const;
  /// Fold every workspace folder inside another into the outer one, which
  /// takes its place in the list, and re-point what named files by it. My
  /// Patches is never let go of.
  void absorb_nested_folders();
  /// The entry's metadata with `change` applied, written and the tree
  /// rebuilt to show it.
  template <typename Change>
  bool update_entry_metadata(const PatchEntry &entry, Change &&change);
  /// The last patch in the preferences follows the active document only, and
  /// only when `remember`.
  void set_document_path(PatchDocument &document,
                         const std::filesystem::path &path,
                         bool remember = true);
  void set_document_selection_path(PatchDocument &document,
                                   const std::filesystem::path &path);
  std::string selection_key(const std::filesystem::path &path) const;
  /// Where a repository-relative path points on disk, spelled so that two
  /// paths naming one file compare equal whatever folder they reach it
  /// through. One no folder resolves stays as it is.
  std::string file_identity(const std::string &relative_path) const;
  /// Put `patch` in the preview document, or in a new one when there is none,
  /// it has unsaved changes or not `reuse_preview`, and activate it.
  DocumentId place_document(const ym2612::Patch &patch,
                            const std::filesystem::path &source_path,
                            const std::filesystem::path &selection_path,
                            bool pinned, bool reuse_preview = true);

  /// What has to follow an entry when it changes path, captured before it
  /// does: every relative path under it is about to change.
  struct Relocation {
    std::filesystem::path from;
    std::filesystem::path to;
    std::optional<std::filesystem::path> workspace_folder;
    struct Follower {
      DocumentId id;
      std::filesystem::path absolute;
      std::string selection_suffix;
    };
    std::vector<Follower> documents;
  };
  /// Empty when the entry is a workspace folder that may not be relocated.
  std::optional<Relocation> prepare_relocation(const PatchEntry &entry,
                                               std::filesystem::path to) const;
  void follow_relocation(const Relocation &relocation, bool renamed);

  megatoy::system::PathService &directories_;
  PreferenceManager &preferences_;
  AudioManager &audio_;
  std::unique_ptr<PatchRepository> repository_;
  std::vector<std::unique_ptr<PatchDocument>> documents_;
  DocumentDiskVersions disk_versions_;
  /// The repository's revision when take_disk_versions() last looked.
  std::uint64_t checked_revision_ = 0;
  DocumentId active_id_ = 0;
  DocumentId next_id_ = 1;
  ym2612::PlaybackSettings playback_;
  SavePathPrompt save_path_prompt_;
  /// What the chip has, whichever document it came from.
  ym2612::Patch last_applied_;
  bool has_applied_patch_ = false;
};

} // namespace patches
