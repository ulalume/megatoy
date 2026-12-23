#pragma once

#include "app/context.hpp"
#include "app/state.hpp"
#include "patches/patch_document.hpp"
#include "ym2612/patch.hpp"
#include <filesystem>
#include <optional>
#include <string>

namespace patches {
struct PatchEntry;
class PatchSession;
}

/// What the app does with the open documents.
namespace app {

/// Open one undo step on the active document: undo returns to the state now,
/// redo to the one at commit_change().
void begin_change(AppContext &ctx, const std::string &label,
                  const std::string &merge_key);
void commit_change(AppContext &ctx);

/// Take back, or repeat, the last step of the active document.
void undo(AppContext &ctx);
void redo(AppContext &ctx);

/// The same on `document`, which becomes the active one first.
void begin_change(AppContext &ctx, patches::DocumentId document,
                  const std::string &label, const std::string &merge_key);
void undo(AppContext &ctx, patches::DocumentId document);
void redo(AppContext &ctx, patches::DocumentId document);

/// Make `document` the active one. An edit still open on the previous one is
/// dropped.
void activate_document(AppContext &ctx, patches::DocumentId document);

/// Bring the document's editor window to the front.
void reveal_document(AppContext &ctx, patches::DocumentId document);

/// Open an untitled patch and show its editor.
void new_patch(AppContext &ctx);

/// Open a browser entry by the preview rules and show it, or say that it
/// cannot be read. `pinned` keeps it open; without `reuse_preview` the
/// preview stays too.
std::optional<patches::DocumentId> open_entry(AppContext &ctx,
                                              const patches::PatchEntry &entry,
                                              bool pinned,
                                              bool reuse_preview = true);

/// Open a patch read from a file outside the browser, as a preview.
void open_dropped_patch(AppContext &ctx, const ym2612::Patch &patch,
                        const std::filesystem::path &source_path);

/// Show what the document's file now holds, as one step undo takes back.
/// Undone, the contents differ from the file and so count as unsaved.
void reload_from_disk(AppContext &ctx, patches::DocumentId document,
                      const ym2612::Patch &patch);

/// Pick up what changed on disk: the browser's tree and the files of open
/// documents, those outside the workspace when `check_outside_files`.
/// A document without unsaved changes shows its file; one with them asks.
void follow_outside_changes(AppContext &ctx, bool check_outside_files);

/// What to ask before a document, or the app, closes. Nothing is shown when
/// there are no unsaved changes.
AppState::ConfirmationState
close_confirmation(const patches::PatchDocument &document);
AppState::ConfirmationState
exit_confirmation(const patches::PatchSession &session);

/// Close a document, asking first when it has unsaved changes.
void request_close_document(AppContext &ctx, patches::DocumentId document);
/// Close a document with whatever it holds.
void close_document(AppContext &ctx, patches::DocumentId document);

/// Save a document and close it. One that needs Save As is activated and the
/// dialog started instead; it stays open.
void save_and_close_document(AppContext &ctx, patches::DocumentId document);

/// Save the one changed document in place and exit once it is clean; a save
/// that does not finish leaves the app open.
void save_and_exit(AppContext &ctx, patches::DocumentId document);

/// Exit without asking about unsaved changes, which are lost.
void discard_and_exit(AppContext &ctx);

} // namespace app
