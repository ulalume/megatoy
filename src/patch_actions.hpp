#pragma once

#include "app/context.hpp"
#include "app/services.hpp"
#include "app/state.hpp"
#include "core/status.hpp"
#include "patches/patch_session.hpp"
#include "platform/host.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <utility>

namespace patch_actions {
namespace detail {
inline void sync_patch_url(AppContext &context) {
  platform::host::current_patch_changed(
      context.services.patch_session.current_patch());
}

/// Puts the active document back to one side of `step`: its contents, and
/// its file where the step gave it another or none.
inline void restore(AppContext &context, const app::History::Step *step,
                    app::History::Snapshot app::History::Step::*side) {
  if (step == nullptr) {
    return;
  }
  auto &session = context.services.patch_session;
  const auto &snapshot = step->*side;
  if (step->changed_file) {
    session.restore_snapshot(snapshot);
  } else {
    session.restore_contents(session.active_document_id(), snapshot.patch);
  }
  sync_patch_url(context);
}
} // namespace detail

/// Take back, or repeat, the last step of the active document.
inline void undo(AppContext &context) {
  detail::restore(context, context.services.history().undo(),
                  &app::History::Step::before);
}
inline void redo(AppContext &context) {
  detail::restore(context, context.services.history().redo(),
                  &app::History::Step::after);
}

/**
 * Open one undo step on the active document: the state now is what undo
 * returns to, the state at commit_change() what redo restores.
 */
inline void begin_change(AppContext &context, const std::string &label,
                         const std::string &merge_key) {
  context.services.history().begin(
      label, merge_key, context.services.patch_session.capture_snapshot());
}

inline void commit_change(AppContext &context) {
  auto &session = context.services.patch_session;
  if (context.services.history().commit(session.capture_snapshot())) {
    detail::sync_patch_url(context);
  }
  session.pin_modified_documents();
}

/**
 * Make `document` the active one. An edit still open on the previous one is
 * dropped rather than recorded against the wrong document.
 */
inline void activate_document(AppContext &context,
                              patches::DocumentId document) {
  auto &session = context.services.patch_session;
  if (document == session.active_document_id() ||
      session.find_document(document) == nullptr) {
    return;
  }
  context.services.history().cancel();
  session.activate(document);
}

/// Bring the document's editor window to the front.
inline void reveal_document(AppContext &context, patches::DocumentId document) {
  context.state.reveal_document = document;
}

/// Open an untitled patch and show its editor.
inline void new_patch(AppContext &context) {
  context.services.history().cancel();
  reveal_document(context,
                  context.services.patch_session.open_new_document());
}

/// Open a browser entry by the preview rules and show it, or say that it
/// cannot be read. `pinned` keeps it open; without `reuse_preview` the
/// preview stays too.
inline std::optional<patches::DocumentId>
open_entry(AppContext &context, const patches::PatchEntry &entry, bool pinned,
           bool reuse_preview = true) {
  context.services.history().cancel();
  const auto document = context.services.patch_session.open_or_activate(
      entry, pinned, reuse_preview);
  if (!document) {
    megatoy::status::error("Failed to load \"" + entry.name + "\"");
    return std::nullopt;
  }
  reveal_document(context, *document);
  return document;
}

/**
 * Show what the document's file now holds, as one step undo takes back.
 * Undone, the contents differ from the file and so count as unsaved.
 */
inline void reload_from_disk(AppContext &context, patches::DocumentId document,
                             const ym2612::Patch &patch) {
  auto &session = context.services.patch_session;
  const auto *open = session.find_document(document);
  if (open == nullptr) {
    return;
  }
  if (document == session.active_document_id()) {
    context.services.history().cancel();
  }
  auto &history = context.services.histories[document];
  history.begin("Reload from Disk", {}, open->capture_snapshot());
  session.accept_disk_version(document, patch, /*replace=*/true);
  if (history.commit(open->capture_snapshot())) {
    detail::sync_patch_url(context);
  }
}

/// Open a patch read from a file outside the browser, as a preview.
inline void open_dropped_patch(AppContext &context, const ym2612::Patch &patch,
                               const std::filesystem::path &source_path) {
  context.services.history().cancel();
  reveal_document(context,
                  context.services.patch_session.open_or_activate_patch(
                      patch, source_path, /*pinned=*/false));
}

} // namespace patch_actions
