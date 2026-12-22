#include "ui_frame_contexts.hpp"

#include "app/document_actions.hpp"
#include "app/services.hpp"
#include "gui/ui_context.hpp"
#include <string>

namespace ui::renderer_detail {

namespace {

/// The undo step opens on the document whose window is being drawn, which
/// the context names only once it exists; FrameContexts sets begin_history.
PatchEditorContext make_patch_editor_context(UiContext &ctx) {
  auto &state = ctx.state;
  return {
      ctx.services.patch_session,
      ctx.services.audio_manager,
      state.prefs,
      [&ctx](patches::DocumentId id) -> DocumentUi & {
        return ctx.view.document_ui(id);
      },
      state.operator_clipboard,
      {},
      [&ctx]() { app::commit_change(ctx); },
      [&ctx](patches::DocumentId id) { app::activate_document(ctx, id); },
      [&ctx](patches::DocumentId id) { app::request_close_document(ctx, id); },
      state.reveal_document,
      ctx.view.editor_dock_id,
      ctx.view.save_as_menu};
}

} // namespace

FrameContexts::FrameContexts(UiContext &ctx)
    : owner(&ctx), patch_editor(make_patch_editor_context(ctx)) {
  patch_editor.begin_history = [&ctx, this](const std::string &label,
                                            const std::string &merge_key) {
    app::activate_document(ctx, patch_editor.document);
    app::begin_change(ctx, label, merge_key);
  };
  patch_editor.reload_from_disk = [&ctx](patches::DocumentId document,
                                         const ym2612::Patch &patch) {
    app::reload_from_disk(ctx, document, patch);
  };
  patch_editor.new_patch = [&ctx]() { app::new_patch(ctx); };
  patch_editor.history =
      [&ctx](patches::DocumentId document) -> app::History & {
    return ctx.services.histories[document];
  };
  patch_editor.undo = [&ctx](patches::DocumentId document) {
    app::activate_document(ctx, document);
    app::undo(ctx);
  };
  patch_editor.redo = [&ctx](patches::DocumentId document) {
    app::activate_document(ctx, document);
    app::redo(ctx);
  };
}

} // namespace ui::renderer_detail
