#include "app/document_actions.hpp"

#include "app/save_actions.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "platform/host.hpp"
#include <utility>

namespace app {
namespace {

void sync_patch_url(AppContext &ctx) {
  platform::host::current_patch_changed(
      ctx.services.patch_session.current_patch());
}

/// Puts the active document back to one side of `step`: its contents, and
/// its file where the step gave it another or none.
void restore(AppContext &ctx, const History::Step *step,
             History::Snapshot History::Step::*side) {
  if (step == nullptr) {
    return;
  }
  auto &session = ctx.services.patch_session;
  const auto &snapshot = step->*side;
  if (step->changed_file) {
    session.restore_snapshot(snapshot);
  } else {
    session.restore_contents(session.active_document_id(), snapshot.patch);
  }
  sync_patch_url(ctx);
}

} // namespace

void begin_change(AppContext &ctx, const std::string &label,
                  const std::string &merge_key) {
  ctx.services.history().begin(label, merge_key,
                               ctx.services.patch_session.capture_snapshot());
}

void commit_change(AppContext &ctx) {
  auto &session = ctx.services.patch_session;
  if (ctx.services.history().commit(session.capture_snapshot())) {
    sync_patch_url(ctx);
  }
  session.pin_modified_documents();
}

void undo(AppContext &ctx) {
  restore(ctx, ctx.services.history().undo(), &History::Step::before);
}

void redo(AppContext &ctx) {
  restore(ctx, ctx.services.history().redo(), &History::Step::after);
}

void begin_change(AppContext &ctx, patches::DocumentId document,
                  const std::string &label, const std::string &merge_key) {
  activate_document(ctx, document);
  begin_change(ctx, label, merge_key);
}

void undo(AppContext &ctx, patches::DocumentId document) {
  activate_document(ctx, document);
  undo(ctx);
}

void redo(AppContext &ctx, patches::DocumentId document) {
  activate_document(ctx, document);
  redo(ctx);
}

void activate_document(AppContext &ctx, patches::DocumentId document) {
  auto &session = ctx.services.patch_session;
  if (document == session.active_document_id() ||
      session.find_document(document) == nullptr) {
    return;
  }
  ctx.services.history().cancel();
  session.activate(document);
}

void reveal_document(AppContext &ctx, patches::DocumentId document) {
  ctx.state.reveal_document = document;
}

void new_patch(AppContext &ctx) {
  ctx.services.history().cancel();
  reveal_document(ctx, ctx.services.patch_session.open_new_document());
}

std::optional<patches::DocumentId> open_entry(AppContext &ctx,
                                              const patches::PatchEntry &entry,
                                              bool pinned, bool reuse_preview) {
  ctx.services.history().cancel();
  const auto document =
      ctx.services.patch_session.open_or_activate(entry, pinned, reuse_preview);
  if (!document) {
    megatoy::status::error("Failed to load \"" + entry.name + "\"");
    return std::nullopt;
  }
  reveal_document(ctx, *document);
  return document;
}

void open_dropped_patch(AppContext &ctx, const ym2612::Patch &patch,
                        const std::filesystem::path &source_path) {
  ctx.services.history().cancel();
  reveal_document(ctx, ctx.services.patch_session.open_or_activate_patch(
                           patch, source_path, /*pinned=*/false));
}

void reload_from_disk(AppContext &ctx, patches::DocumentId document,
                      const ym2612::Patch &patch) {
  auto &session = ctx.services.patch_session;
  const auto *open = session.find_document(document);
  if (open == nullptr) {
    return;
  }
  auto &history = ctx.services.histories[document];
  history.begin("Reload from Disk", {}, open->capture_snapshot());
  session.accept_disk_version(document, patch, /*replace=*/true);
  if (history.commit(open->capture_snapshot())) {
    sync_patch_url(ctx);
  }
}

void follow_outside_changes(AppContext &ctx, bool check_outside_files) {
  auto &session = ctx.services.patch_session;
  auto &repository = session.repository();
  const bool outside = repository.take_outside_change();
  if (outside || repository.has_directory_changed()) {
    repository.refresh();
  } else if (!session.tree_read_again() &&
             (!check_outside_files || !session.outside_file_changed())) {
    return;
  }
  for (auto &version : session.take_disk_versions()) {
    auto *document = session.find_document(version.document);
    if (document == nullptr) {
      continue;
    }
    if (document->is_modified()) {
      document->set_disk_version(std::move(version.patch));
    } else {
      reload_from_disk(ctx, version.document, version.patch);
    }
  }
}

AppState::ConfirmationState
close_confirmation(const patches::PatchDocument &document) {
  if (!document.is_modified()) {
    return {};
  }
  return {true,
          "Save changes to \"" + patches::document_label(document) +
              "\" before closing?",
          AppState::ConfirmationState::Operation::Close, document.id()};
}

AppState::ConfirmationState
exit_confirmation(const patches::PatchSession &session) {
  constexpr auto kExit = AppState::ConfirmationState::Operation::Exit;
  const auto modified = session.modified_document_count();
  if (modified == 0) {
    return {};
  }
  if (modified > 1) {
    return {true,
            std::to_string(modified) +
                " patches have unsaved changes. Do you want to discard them "
                "and exit?",
            kExit};
  }
  for (const auto &document : session.documents()) {
    if (document->is_modified() && session.can_save_in_place(*document)) {
      return {true,
              "Save changes to \"" + patches::document_label(*document) +
                  "\" before exiting?",
              kExit, document->id()};
    }
  }
  return {true,
          "You have unsaved changes. Do you want to discard them and exit?",
          kExit};
}

void request_close_document(AppContext &ctx, patches::DocumentId document) {
  const auto &session = ctx.services.patch_session;
  if (!session.can_close_document(document)) {
    return;
  }
  const auto question = close_confirmation(*session.find_document(document));
  if (question.show_unsaved_changes_dialog) {
    ctx.state.confirmation_state = question;
  } else {
    close_document(ctx, document);
  }
}

void close_document(AppContext &ctx, patches::DocumentId document) {
  auto &session = ctx.services.patch_session;
  if (session.find_document(document) == nullptr) {
    return;
  }
  const bool was_active = document == session.active_document_id();
  if (was_active) {
    ctx.services.history().cancel();
  }
  session.close_document(document);
  if (was_active) {
    reveal_document(ctx, session.active_document_id());
  }
}

void save_and_close_document(AppContext &ctx, patches::DocumentId document) {
  auto &session = ctx.services.patch_session;
  if (session.find_document(document) == nullptr) {
    return;
  }
  activate_document(ctx, document);
  reveal_document(ctx, document);
  if (!session.can_save_in_place(session.active_document())) {
    ctx.state.save_as_state.requested = true;
    return;
  }
  save_in_place(session);
  const auto *saved = session.find_document(document);
  if (saved != nullptr && !saved->is_modified()) {
    close_document(ctx, document);
  }
}

void save_and_exit(AppContext &ctx, patches::DocumentId document) {
  auto &session = ctx.services.patch_session;
  if (session.find_document(document) == nullptr) {
    return;
  }
  activate_document(ctx, document);
  save_in_place(session);
  if (session.modified_document_count() == 0) {
    ctx.state.exit_requested = true;
  }
}

void discard_and_exit(AppContext &ctx) {
  ctx.state.exit_requested = true;
  ctx.services.patch_session.mark_all_clean();
}

} // namespace app
