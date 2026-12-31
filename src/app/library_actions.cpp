#include "app/library_actions.hpp"

#include "app/document_actions.hpp"
#include "app/file_prompts.hpp"
#include "app/library_undo.hpp"
#include "app/save_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "patches/filename_utils.hpp"
#include "patches/patch_entry_actions.hpp"
#include "patches/patch_write.hpp"
#include "patches/save_as_dialog.hpp"
#include "platform/file_manager.hpp"
#include "platform/file_system.hpp"
#include "platform/platform_config.hpp"
#include "platform/system_text.hpp"
#include "platform/trash.hpp"
#if defined(__EMSCRIPTEN__)
#include "core/files.hpp"
#include "platform/path_service.hpp"
#include "platform/web/storage.hpp"
#include "web/download.hpp"
#include "web/files.hpp"
#include "workspace/stored_folders.hpp"
#endif
#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace app {

void request_workspace_folder_removal(AppContext &ctx,
                                      const std::filesystem::path &path) {
  auto &preferences = ctx.services.preference_manager;
  if (preferences.workspace_folder_is_protected(path)) {
    megatoy::status::error("\"My Patches\" cannot be removed.");
    return;
  }

#if defined(__EMSCRIPTEN__)
  std::string name = path.filename().string();
  if (name.empty()) {
    name = path.string();
  }
  ctx.state.danger_confirmation = {
      "Delete Folder?",
      "Delete \"" + name +
          "\"?\n\nThis permanently deletes the folder and all of its patches "
          "from browser storage. This cannot be undone.",
      "Delete", [&ctx, path, name]() {
        // The deletion is only safe on directories this app manages: a folder
        // still registered in the workspace and sitting directly inside the
        // browser storage root. Anything else means stale UI state.
        if (!ctx.services.preference_manager.workspace().contains(path) ||
            !megatoy::files::paths_equal(
                path.parent_path(),
                platform::PathService::web_storage_root())) {
          megatoy::status::error("Could not delete \"" + name +
                                 "\": not a workspace folder.");
          return;
        }
        // Until IndexedDB has the change a reload brings the folder back, so
        // the workspace keeps it until then. The callback runs on the main
        // thread, on a later frame.
        const bool started = platform::web::begin_folder_delete(
            path, [&ctx, path, name](bool ok, const std::string &error) {
              if (!ok) {
                megatoy::status::error(
                    "Could not persist the deletion: " + error +
                        " -- the folder may reappear after a reload.",
                    megatoy::status::lasts::kUntilClosed);
                return;
              }
              if (!ctx.services.preference_manager.remove_workspace_folder(
                      path)) {
                megatoy::status::error("Could not remove \"" + name +
                                       "\" from the workspace.");
                return;
              }
              ctx.services.patch_session.sync_workspace();
              megatoy::status::success("Deleted \"" + name + "\".");
            });
        if (!started) {
          megatoy::status::warning("Another storage operation is in progress.");
        }
      }};
#else
  if (preferences.remove_workspace_folder(path)) {
    ctx.services.patch_session.sync_workspace();
  }
#endif
}

/// Patches under an entry, for telling the user what a rename will cost.
static std::size_t count_patches(const patches::PatchEntry &entry) {
  if (!entry.is_directory) {
    return 1;
  }
  std::size_t total = 0;
  for (const auto &child : entry.children) {
    total += count_patches(child);
  }
  return total;
}

/// Run `action`, on the web only once a folder big enough to keep browser
/// storage busy for a while has been confirmed.
static void confirm_large_folder_change(AppContext &ctx,
                                        const patches::PatchEntry &entry,
                                        const std::string &verb,
                                        const std::string &gerund,
                                        std::function<void()> action) {
  constexpr std::size_t kWarnThreshold = 200;
  const std::size_t patches = platform::is_web() && patches::is_folder(entry)
                                  ? count_patches(entry)
                                  : 0;
  if (patches < kWarnThreshold) {
    action();
    return;
  }
  ctx.state.danger_confirmation = {
      verb + " Folder?",
      "\"" + entry.name + "\" holds " + std::to_string(patches) +
          " patches.\n\n" + gerund + " may take a while.",
      verb, std::move(action)};
}

/// Says `message`, offering `undo` when it is given; `touched` is what changed.
/// On the web a folder's change waits for browser storage first: when that
/// fails, `failed` runs and the user is told `failure` and what is `undone`.
static void report_done(bool folder, const std::string &progress,
                        const std::string &message,
                        std::vector<std::filesystem::path> touched,
                        std::function<void()> undo, const std::string &failure,
                        const std::string &undone = {},
                        std::function<void()> failed = {}) {
  auto done = [message, touched = std::move(touched),
               undo = std::move(undo)]() {
    if (undo) {
      offer_undo(message, touched, undo);
    } else {
      megatoy::status::success(message);
    }
  };
#if defined(__EMSCRIPTEN__)
  if (folder) {
    const bool started = platform::web::begin_awaited_flush(
        {.progress = progress,
         .done = [done, failure, undone, failed](bool ok,
                                                 const std::string &error) {
           if (ok) {
             done();
             return;
           }
           if (failed) {
             failed();
           }
           megatoy::status::error(failure + ": " + error +
                                  (undone.empty() ? "" : " -- " + undone));
         }});
    if (!started) {
      megatoy::status::warning("Another storage operation is in progress.");
    }
    return;
  }
#endif
  done();
}

/// A folder moved or renamed to `new_path` that storage could not keep:
/// IndexedDB still has it at `old_path`, so a workspace folder registered
/// there has to point back or a reload finds it missing.
static std::function<void()>
workspace_rollback(AppContext &ctx, const std::filesystem::path &old_path,
                   const std::filesystem::path &new_path) {
  if (ctx.services.preference_manager.workspace().find(new_path) == nullptr) {
    return {};
  }
  return [&ctx, old_path, new_path]() {
    ctx.services.preference_manager.rename_workspace_folder(new_path, old_path);
  };
}

/// Puts `kept` back and gives the documents `detached` their file again.
static std::function<void()>
restoring(AppContext &ctx, patches::DeletedEntry kept,
          std::vector<patches::PatchSession::DetachedDocument> detached,
          std::string name) {
  // Shared, not copied, by the callbacks it passes through.
  return [&ctx,
          kept = std::make_shared<const patches::DeletedEntry>(std::move(kept)),
          detached = std::move(detached), name = std::move(name)]() {
    auto &session = ctx.services.patch_session;
    if (!session.repository().restore(*kept)) {
      megatoy::status::error("Could not restore \"" + name + "\".");
      return;
    }
    session.reattach(detached);
    report_done(kept->is_directory, "Restoring \"" + name + "\"...",
                "Restored \"" + name + "\".", {}, {},
                "Could not save the restore");
  };
}

static void perform_patch_deletion(AppContext &ctx,
                                   const patches::PatchEntry &entry) {
  auto &session = ctx.services.patch_session;
  std::optional<patches::DeletedEntry> kept;
  std::vector<patches::PatchSession::DetachedDocument> detached;
  std::string message;
  if (platform::trash::available()) {
    const std::string trash = platform::trash::name();
    kept = session.trash_patch(entry, &detached);
    if (!kept) {
      megatoy::status::post(megatoy::status::Severity::Error,
                            "Could not move \"" + entry.name + "\" to the " +
                                trash + ".",
                            megatoy::status::lasts::kUntilClosed,
                            {platform::reveal_in_file_manager_label(),
                             [path = entry.full_path]() {
                               platform::reveal_in_file_manager(path);
                             }});
      return;
    }
    message = "Moved \"" + entry.name + "\" to the " + trash + ".";
    // Gone from here, but with no word of where to put it back from.
    if (kept->trashed.empty()) {
      kept.reset();
    }
  } else {
    kept = patches::keep_for_restore(entry.full_path);
    if (!session.delete_patch(entry, &detached)) {
      megatoy::status::error("Could not delete \"" + entry.name + "\".");
      return;
    }
    message = "Deleted \"" + entry.name + "\".";
  }
  auto undo =
      kept ? restoring(ctx, std::move(*kept), std::move(detached), entry.name)
           : std::function<void()>();
  report_done(patches::is_folder(entry), "Deleting \"" + entry.name + "\"...",
              message, {entry.full_path}, std::move(undo),
              "Could not save the deletion");
}

void request_patch_deletion(AppContext &ctx, const patches::PatchEntry &entry) {
  const auto &repository = ctx.services.patch_session.repository();
  if (!repository.can_delete_patch(entry)) {
    return;
  }

  const bool folder = patches::is_folder(entry);
  const std::size_t patches = folder ? count_patches(entry) : 0;
  const std::string what =
      !folder        ? "it"
      : patches == 0 ? "the folder"
                     : "the folder and the " + std::to_string(patches) +
                           (patches == 1 ? " patch" : " patches") + " in it";
  const auto unlisted = folder ? patches::unlisted_files(entry.full_path)
                               : std::optional<std::size_t>(0);
  const std::string others =
      !unlisted ? "\n\nIt may also hold files the Library does not show, "
                  "which go with it."
      : *unlisted == 0 ? ""
                       : "\n\nIt also holds " + std::to_string(*unlisted) +
                             (*unlisted == 1 ? " file" : " files") +
                             " the Library does not show, which go with it.";
  const auto perform = [&ctx, entry]() { perform_patch_deletion(ctx, entry); };
  if (platform::trash::available()) {
    const std::string trash = platform::trash::name();
    ctx.state.danger_confirmation = {"Move to " + trash + "?",
                                     "Move \"" + entry.name + "\" to the " +
                                         trash + "?\n\nThis moves " + what +
                                         " to the " + trash + "." + others,
                                     "Move to " + trash, perform};
    return;
  }
  const std::string location =
      platform::is_web() ? "from browser storage" : "from disk";
  ctx.state.danger_confirmation = {folder ? "Delete Folder?" : "Delete Patch?",
                                   "Delete \"" + entry.name +
                                       "\"?\n\nThis deletes " + what + " " +
                                       location + "." + others,
                                   "Delete", perform};
}

/// The entry listed at `path`, as the tree has it now, copied: the change it
/// is passed to rebuilds the tree.
static std::optional<patches::PatchEntry>
entry_at(AppContext &ctx, const std::filesystem::path &path) {
  const auto *entry =
      ctx.services.patch_session.repository().find_by_full_path(path);
  return entry != nullptr ? std::optional(*entry) : std::nullopt;
}

/// Has the undo steps of the open documents follow; false when nothing was
/// relocated.
static bool
followed_by_undo(AppContext &ctx,
                 const std::optional<patches::Relocation> &relocation) {
  if (relocation) {
    for (auto &[document, history] : ctx.services.histories) {
      history.follow(*relocation);
    }
  }
  return relocation.has_value();
}

static void perform_patch_rename(AppContext &ctx,
                                 const patches::PatchEntry &entry,
                                 const std::string &new_stem, bool undoable) {
  if (!followed_by_undo(
          ctx, ctx.services.patch_session.rename_patch(entry, new_stem))) {
    megatoy::status::error("Could not rename \"" + entry.name + "\".");
    return;
  }
  const std::string old_stem = patches::renamable_name(entry);
  const auto renamed = patches::renamed_path(entry, new_stem);
  std::function<void()> undo;
  if (undoable) {
    undo = [&ctx, renamed, old_stem]() {
      if (const auto now = entry_at(ctx, renamed)) {
        perform_patch_rename(ctx, *now, old_stem, false);
      } else {
        megatoy::status::error("Could not undo the rename.");
      }
    };
  }
  const std::string message = "Renamed to \"" + new_stem + "\".";
  report_done(patches::is_folder(entry), "Renaming \"" + entry.name + "\"...",
              message, {renamed}, std::move(undo), "Could not save the rename",
              "the old name comes back after a reload.",
              workspace_rollback(ctx, entry.full_path, renamed));
}

static void perform_patch_move(AppContext &ctx,
                               const patches::PatchEntry &entry,
                               const patches::PatchEntry &destination,
                               bool undoable) {
  const auto target = destination.full_path / entry.full_path.filename();
  std::error_code error;
  if (std::filesystem::exists(target, error)) {
    megatoy::status::error("\"" + destination.name + "\" already has \"" +
                           entry.name + "\".");
    return;
  }
  if (error || !followed_by_undo(ctx, ctx.services.patch_session.move_patch(
                                          entry, destination))) {
    megatoy::status::error("Could not move \"" + entry.name + "\".");
    return;
  }
  std::function<void()> undo;
  if (undoable) {
    undo = [&ctx, target, from = entry.full_path.parent_path()]() {
      const auto moved = entry_at(ctx, target);
      const auto back = entry_at(ctx, from);
      if (moved && back) {
        perform_patch_move(ctx, *moved, *back, false);
      } else {
        megatoy::status::error("Could not undo the move.");
      }
    };
  }
  const std::string message =
      "Moved \"" + entry.name + "\" to \"" + destination.name + "\".";
  report_done(patches::is_folder(entry), "Moving \"" + entry.name + "\"...",
              message, {target}, std::move(undo), "Could not save the move",
              "it moves back after a reload.",
              workspace_rollback(ctx, entry.full_path, target));
}

void request_patch_move(AppContext &ctx, const patches::PatchEntry &entry,
                        const patches::PatchEntry &destination) {
  confirm_large_folder_change(
      ctx, entry, "Move", "Moving", [&ctx, entry, destination]() {
        perform_patch_move(ctx, entry, destination, true);
      });
}

static bool any_folder(const std::vector<std::filesystem::path> &paths) {
  return std::any_of(paths.begin(), paths.end(), [](const auto &path) {
    std::error_code ec;
    return std::filesystem::is_directory(path, ec);
  });
}

/// Undo for copies just made: they are taken away again, and on the web a
/// folder among them waits for browser storage.
static std::function<void()>
undo_copies(AppContext &ctx, std::vector<std::filesystem::path> copies) {
  // Shared, not copied, by the toast that holds it.
  return [&ctx,
          copies = std::make_shared<const std::vector<std::filesystem::path>>(
              std::move(copies))]() {
    const bool folders = any_folder(*copies);
    if (!ctx.services.patch_session.remove_copies(*copies)) {
      megatoy::status::error("Could not remove every copy.");
      return;
    }
    report_done(folders, "Removing the copy...",
                copies->size() == 1 ? "Removed the copy."
                                    : "Removed the copies.",
                {}, {}, "Could not save the removal",
                "the copy comes back after a reload.");
  };
}

/// Tells the user about copies just made, with Undo, once browser storage
/// has a folder among them.
static void report_copies(AppContext &ctx, const std::string &message,
                          const std::vector<std::filesystem::path> &copies,
                          const std::string &destination) {
  report_done(any_folder(copies), "Copying to \"" + destination + "\"...",
              message, copies, undo_copies(ctx, copies),
              "Could not save the copy", "it is gone after a reload.");
}

static void perform_patch_copy(AppContext &ctx,
                               const patches::PatchEntry &entry,
                               const patches::PatchEntry &destination) {
  // A patch inside a bank or a package becomes a file of its own.
  const auto copy = ctx.services.patch_session.repository().copy_patch(
      entry, destination, patches::kFallbackSaveAsExtension);
  if (!copy) {
    megatoy::status::error("Could not copy \"" + entry.name + "\".");
    return;
  }
  report_copies(
      ctx, "Copied \"" + entry.name + "\" to \"" + destination.name + "\".",
      {*copy}, destination.name);
}

void request_patch_copy(AppContext &ctx, const patches::PatchEntry &entry,
                        const patches::PatchEntry &destination) {
  confirm_large_folder_change(ctx, entry, "Copy", "Copying",
                              [&ctx, entry, destination]() {
                                perform_patch_copy(ctx, entry, destination);
                              });
}

void request_files_copy(AppContext &ctx,
                        const std::vector<std::filesystem::path> &files,
                        const patches::PatchEntry &destination) {
  std::size_t skipped = 0;
  const auto copies = ctx.services.patch_session.repository().copy_files_in(
      files, destination, skipped);
  if (copies.empty()) {
    const std::string what =
        files.size() == 1 ? "\"" + files.front().filename().string() + "\""
                          : "these items";
    megatoy::status::warning("Nothing in " + what +
                                 " is a patch megatoy reads, so nothing was "
                                 "copied.",
                             megatoy::status::lasts::kMedium);
    return;
  }
  const std::string unread =
      skipped == 0 ? ""
                   : " " + std::to_string(skipped) +
                         (skipped == 1 ? " item holds" : " items hold") +
                         " no patch megatoy reads.";
  report_copies(ctx,
                (copies.size() == 1
                     ? "Copied \"" + copies.front().filename().string() + "\""
                     : "Copied " + std::to_string(copies.size()) + " items") +
                    " to \"" + destination.name + "\"." + unread,
                copies, destination.name);
}

#if defined(__EMSCRIPTEN__)
void request_files_import(AppContext &ctx) {
  web::import_files([&ctx](const std::vector<std::filesystem::path> &files) {
    const auto *home =
        ctx.services.patch_session.repository().find_by_full_path(
            megatoy::workspace::my_patches_folder());
    if (home == nullptr) {
      return;
    }
    // Copying rebuilds the tree the entry lives in.
    const patches::PatchEntry destination = *home;
    request_files_copy(ctx, files, destination);
  });
}
#endif

void request_patch_rename(AppContext &ctx, const patches::PatchEntry &entry) {
  auto &session = ctx.services.patch_session;
  if (!session.repository().can_rename_patch(entry)) {
    return;
  }

  const bool folder = patches::is_folder(entry);
  const std::string title = folder ? "Rename Folder" : "Rename Patch";
  const std::string label = folder ? "Folder name" : "Filename";
  const std::string initial =
      platform::composed(patches::renamable_name(entry));

  ctx.state.text_prompt = {
      title,
      label,
      initial,
      "Rename",
      [&ctx, entry](const std::string &new_stem) {
        confirm_large_folder_change(
            ctx, entry, "Rename", "Renaming", [&ctx, entry, new_stem]() {
              perform_patch_rename(ctx, entry, new_stem, true);
            });
      },
      [entry, folder](const std::string &new_stem) {
        if (new_stem.empty()) {
          return std::string(folder ? "Folder name cannot be empty."
                                    : "Filename cannot be empty.");
        }
        if (patches::sanitize_filename(new_stem) != new_stem) {
          return std::string("Name contains invalid characters.");
        }

        const auto target = patches::renamed_path(entry, new_stem);
        std::error_code error;
        if (!std::filesystem::exists(target, error)) {
          return error ? std::string("Could not check the target name.")
                       : std::string{};
        }
        if (std::filesystem::equivalent(entry.full_path, target, error) &&
            !error) {
          return std::string{};
        }
        return std::string(folder ? "A folder with that name already exists."
                                  : "A file with that name already exists.");
      }};
}

/// Ask for a name and a format, then write the new patch and open it.
void request_new_patch(AppContext &ctx, const std::filesystem::path &folder) {
  auto &session = ctx.services.patch_session;
  if (!session.can_create_patch_in(folder)) {
    return;
  }
  auto formats = session.save_formats();
  const std::string extension = formats.front().extension;
  ctx.state.new_patch_prompt = {
      folder, std::move(formats), extension,
      [&ctx, folder](const std::string &name, const std::string &extension) {
        auto &patch_session = ctx.services.patch_session;
        const auto result =
            patch_session.create_patch_in(folder, name, extension);
        if (result.is_success()) {
          reveal_document(ctx, patch_session.active_document_id());
          megatoy::status::success("Created \"" +
                                   result.path.filename().string() + "\".");
        } else {
          megatoy::status::error(result.error_message);
        }
      }};
}

/// Ask for a name, then create the folder. The editor is left as it is.
void request_new_folder(AppContext &ctx, const std::filesystem::path &parent) {
  if (!ctx.services.patch_session.can_create_patch_in(parent)) {
    return;
  }
  std::vector<std::string> existing;
  for (const auto &item : platform::read_directory(parent)) {
    existing.push_back(item.path.filename().string());
  }
  ctx.state.text_prompt = {
      "New Folder",
      "Folder name",
      patches::unused_folder_name(existing, "New folder"),
      "Create",
      [&ctx, parent](const std::string &name) {
        const auto result =
            ctx.services.patch_session.create_folder_in(parent, name);
        if (result.is_success()) {
          megatoy::status::success("Created \"" + name + "\".");
        } else {
          megatoy::status::error(result.error_message);
        }
      },
      [parent](const std::string &name) {
        return patches::new_folder_name_error(name, parent);
      }};
}

/// The entry's own folder, when a copy may be written into it.
static std::optional<std::filesystem::path>
writable_entry_folder(AppContext &ctx, const patches::PatchEntry &entry) {
  const auto folder = entry.full_path.parent_path();
  const auto *owner =
      ctx.services.preference_manager.workspace().owner_of(folder);
  if (owner == nullptr || !owner->writable) {
    return std::nullopt;
  }
  return folder;
}

/// Opens a copy just written and listed, kept open. `patch` is what was
/// written, for a copy outside the workspace that the Library does not list.
static void open_duplicate(AppContext &ctx, const std::filesystem::path &path,
                           const ym2612::Patch &patch) {
  auto &session = ctx.services.patch_session;
  megatoy::status::success("Saved " + session.path_label(path));
  ctx.services.history().cancel();
  auto document = session.open_path(path, /*pinned=*/true);
  if (!document) {
    document = session.open_or_activate_patch(patch, path, /*pinned=*/true);
  }
  reveal_document(ctx, *document);
}

#if defined(__EMSCRIPTEN__)
void download_folder(const std::filesystem::path &folder) {
  if (web::download_workspace_path(folder)) {
    megatoy::status::success("Download started.");
  } else {
    megatoy::status::error("Failed to prepare download.");
  }
}

/// Hand one tree entry's patch to the browser, in the chosen format.
void download_patch_entry(AppContext &ctx, const patches::PatchEntry &entry,
                          const std::string &extension) {
  ym2612::Patch patch;
  if (!ctx.services.patch_session.repository().load_patch(entry, patch)) {
    megatoy::status::error("Could not read \"" + entry.name + "\".");
    return;
  }
  download_patch_as(patch, extension, patches::entry_stem(entry),
                    entry.full_path);
}
#endif

/// Copy the entry's patch to a new file and open the copy.
void request_patch_duplicate(AppContext &ctx,
                             const patches::PatchEntry &entry) {
  auto &session = ctx.services.patch_session;
  ym2612::Patch patch;
  if (!session.repository().load_patch(entry, patch)) {
    megatoy::status::error("Could not read \"" + entry.name + "\".");
    return;
  }
  const std::string stem = patches::duplicate_stem(patches::entry_stem(entry));
  const std::string extension = patches::default_save_as_extension(
      entry.full_path.extension().string(), session.save_formats());
  const auto source_folder = writable_entry_folder(ctx, entry);

#if defined(__EMSCRIPTEN__)
  // No file dialog to name the copy, so the dialog at the top level does.
  auto &duplicate = ctx.state.patch_duplicate_state;
  duplicate.patch = std::move(patch);
  duplicate.source = entry.full_path;
  duplicate.metadata = entry.metadata;
  duplicate.dialog = {
      stem, extension,
      patches::save_as_initial_folder(
          patches::save_as_folder_choices(
              session.repository().workspace().folders()),
          source_folder.value_or(megatoy::workspace::my_patches_folder()))};
#else
  const auto start_directory = source_folder.value_or(
      ctx.services.preference_manager.last_save_directory());
  const auto formats = session.save_formats();
  auto answer = ask_save_path({start_directory, stem, formats, extension});
  if (answer.status == patches::SavePathAnswer::Status::Cancelled) {
    return;
  }
  if (answer.status != patches::SavePathAnswer::Status::Chosen) {
    megatoy::status::error("Failed to save patch");
    return;
  }

  const auto selected =
      patches::with_save_extension(std::move(answer.path), formats, extension);
  patch.name = selected.stem().string();
  if (!formats::write_patch(patch, selected, entry.full_path)) {
    megatoy::status::error("Failed to write " + session.path_label(selected));
    return;
  }
  ctx.services.preference_manager.set_last_save_directory(
      selected.parent_path());
  if (selected != entry.full_path) {
    session.repository().copy_patch_metadata(entry.metadata, selected);
  }
  session.repository().refresh();
  open_duplicate(ctx, selected, patch);
#endif
}

void save_patch_duplicate(AppContext &ctx,
                          const AppState::PatchSaveRequest &answer) {
  auto &repository = ctx.services.patch_session.repository();
  const auto &duplicate = ctx.state.patch_duplicate_state;
  const auto result = repository.save_patch_in(
      answer.folder, duplicate.patch, answer.stem, answer.overwrites,
      answer.extension, duplicate.metadata, duplicate.source);
  if (result.is_success()) {
    open_duplicate(ctx, result.path, duplicate.patch);
  } else {
    megatoy::status::error(result.is_duplicated()
                               ? "A patch named \"" + answer.stem +
                                     "\" already exists."
                               : result.error_message);
  }
}

} // namespace app
