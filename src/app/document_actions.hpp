#pragma once

#include "app/context.hpp"
#include "patches/patch_document.hpp"
#include "ym2612/patch.hpp"
#include <filesystem>
#include <optional>
#include <string>

namespace patches {
struct PatchEntry;
}

/// What the app does with the open documents.
namespace app {

/**
 * Open one undo step on the active document: the state now is what undo
 * returns to, the state at commit_change() what redo restores.
 */
void begin_change(AppContext &ctx, const std::string &label,
                  const std::string &merge_key);
void commit_change(AppContext &ctx);

/// Take back, or repeat, the last step of the active document.
void undo(AppContext &ctx);
void redo(AppContext &ctx);

/**
 * Make `document` the active one. An edit still open on the previous one is
 * dropped rather than recorded against the wrong document.
 */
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

/**
 * Show what the document's file now holds, as one step undo takes back.
 * Undone, the contents differ from the file and so count as unsaved.
 */
void reload_from_disk(AppContext &ctx, patches::DocumentId document,
                      const ym2612::Patch &patch);

/**
 * Pick up what changed outside megatoy: the browser's tree, and the open
 * documents whose file was written or removed, in the workspace or, when
 * `check_outside_files`, beyond it. One without unsaved changes shows the
 * file's new contents; one with them keeps its own and asks.
 */
void follow_outside_changes(AppContext &ctx, bool check_outside_files);

/// Close a document, asking first when it has unsaved changes.
void request_close_document(AppContext &ctx, patches::DocumentId document);
/// Close a document with whatever it holds.
void close_document(AppContext &ctx, patches::DocumentId document);

/**
 * Save a document and close it. One that has to be saved through Save As is
 * activated and the dialog started instead; it stays open, to be closed
 * again once saved.
 */
void save_and_close_document(AppContext &ctx, patches::DocumentId document);

/// Save the one changed document in place and exit once it is clean; a save
/// that does not finish leaves the app open.
void save_and_exit(AppContext &ctx, patches::DocumentId document);

} // namespace app
