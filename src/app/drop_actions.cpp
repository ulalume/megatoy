#include "app/drop_actions.hpp"

#include "app/document_actions.hpp"
#include "app/file_prompts.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "formats/patch_loader.hpp"
#include <string>
#include <system_error>
#include <utility>

namespace app {
namespace {

void fail_drop(AppContext &ctx, const std::string &message) {
  cancel_drop(ctx);
  megatoy::status::error(message.empty() ? "Unsupported file format."
                                         : message);
}

} // namespace

void handle_drop(AppContext &ctx, const std::filesystem::path &path) {
  std::error_code ec;
  if (!std::filesystem::is_directory(path, ec)) {
    handle_drop_into(ctx, path,
                     [&ctx](const ym2612::Patch &patch,
                            const std::filesystem::path &source_path) {
                       open_dropped_patch(ctx, patch, source_path);
                     });
    return;
  }
  add_workspace_folder(ctx, path, [&ctx, name = path.filename().string()]() {
    ctx.services.patch_session.sync_workspace();
    megatoy::status::success("Added \"" + name + "\" to the workspace.");
  });
  cancel_drop(ctx);
}

void handle_drop_into(AppContext &ctx, const std::filesystem::path &path,
                      AppState::DropState::ApplyPatch apply) {
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec)) {
    fail_drop(ctx, "Drop a patch file here, not a folder.");
    return;
  }
  auto result = formats::load_patch_from_file(path);
  if (result.status == formats::PatchLoadStatus::MultiInstrument) {
    auto &drop = ctx.state.drop_state;
    drop.instruments = std::move(result.patches);
    drop.pending_instruments_path = path;
    drop.selected_instrument = 0;
    drop.show_picker_for_multiple_instruments = true;
    drop.apply = std::move(apply);
  } else if (result.status != formats::PatchLoadStatus::Success) {
    fail_drop(ctx, result.message);
  } else if (result.patches.empty()) {
    fail_drop(ctx, "No instruments found.");
  } else {
    cancel_drop(ctx);
    apply(result.patches.front(), path);
  }
}

void apply_dropped_patch(AppContext &ctx, std::size_t index) {
  auto drop = std::exchange(ctx.state.drop_state, {});
  if (index >= drop.instruments.size()) {
    return;
  }
  auto &patch = drop.instruments[index];
  if (patch.name.empty()) {
    patch.name = drop.pending_instruments_path.stem().string();
  }
  drop.apply(patch, drop.pending_instruments_path);
}

void cancel_drop(AppContext &ctx) { ctx.state.drop_state = {}; }

} // namespace app
