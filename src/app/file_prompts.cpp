#include "app/file_prompts.hpp"

#include "app/context.hpp"
#include "app/services.hpp"
#include "core/status.hpp"
#include "platform/file_dialog.hpp"
#if defined(MEGATOY_PLATFORM_WEB)
#include "platform/import_pipeline.hpp"
#include "platform/web/web_folder_import.hpp"
#include "system/path_service.hpp"
#else
#include "patches/background_folder_scan.hpp"
#include "workspace/path_policy.hpp"
#endif

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace app {

patches::SavePathAnswer ask_save_path(const patches::SavePathRequest &request) {
  using Status = patches::SavePathAnswer::Status;
  std::vector<platform::file_dialog::FileFilter> filters;
  for (const auto &format :
       patches::save_dialog_formats(request.formats, request.extension)) {
    filters.push_back({format.display_name(), {format.extension.substr(1)}});
  }

  std::filesystem::path selected;
  switch (platform::file_dialog::save_file(request.start_directory,
                                           request.stem, filters, selected)) {
  case platform::file_dialog::DialogResult::Ok:
    return {Status::Chosen, std::move(selected)};
  case platform::file_dialog::DialogResult::Cancelled:
    return {Status::Cancelled, {}};
  case platform::file_dialog::DialogResult::Error:
    break;
  }
  return {Status::Failed, {}};
}

void request_add_workspace_folder(AppContext &ctx) {
#if defined(MEGATOY_PLATFORM_WEB)
  platform::web::import_folder(
      megatoy::system::PathService::web_storage_root(),
      [&ctx](platform::web::FolderImportResult result) {
        add_imported_folder(ctx, result, "Folder import failed: ");
      });
#else
  std::filesystem::path chosen;
  if (platform::file_dialog::pick_folder(
          ctx.services.preference_manager.last_save_directory(), chosen) ==
      platform::file_dialog::DialogResult::Ok) {
    add_workspace_folder(
        ctx, chosen, [&ctx]() { ctx.services.patch_session.sync_workspace(); });
  }
#endif
}

void add_workspace_folder(AppContext &ctx, const std::filesystem::path &chosen,
                          std::function<void()> added) {
  auto &preferences = ctx.services.preference_manager;
#if defined(MEGATOY_PLATFORM_WEB)
  if (preferences.add_workspace_folder(chosen)) {
    added();
  } else {
    megatoy::status::warning("\"" + chosen.filename().string() +
                             "\" is already in the workspace.");
  }
#else
  using megatoy::status::lasts::kMedium;
  const auto &workspace = preferences.workspace();
  // As the workspace will store it, which is what the parse cache is keyed by.
  const auto folder = megatoy::workspace::normalize_path(chosen);
  const std::string name = "\"" + folder.filename().string() + "\"";
  if (const auto *outer = workspace.enclosing(folder)) {
    megatoy::status::warning(name + " is already in the workspace, inside \"" +
                                 outer->name + "\".",
                             kMedium);
    return;
  }
  const auto inside = workspace.enclosed_by(folder);
  std::string merged;
  for (const auto *inner : inside) {
    if (preferences.workspace_folder_is_protected(inner->path)) {
      megatoy::status::warning(name + " holds \"" + inner->name +
                                   "\", which cannot leave the workspace.",
                               kMedium);
      return;
    }
    merged += (merged.empty() ? "\"" : ", \"") + inner->name + "\"";
  }

  // Scanned on a worker first: the first parse of a folder with thousands of
  // banks would hold up the UI thread for seconds.
  auto scan = [&preferences, folder, name, added = std::move(added)]() {
    const bool started = patches::background_folder_scan::begin(
        folder, [&preferences, folder, name, added](bool cancelled) {
          if (cancelled) {
            megatoy::status::info("Folder scan cancelled.");
          } else if (preferences.add_workspace_folder(folder)) {
            added();
          } else {
            megatoy::status::warning(name + " is already in the workspace.");
          }
        });
    if (!started) {
      megatoy::status::warning("Another folder scan is in progress.");
    }
  };
  if (inside.empty()) {
    scan();
    return;
  }
  ctx.state.danger_confirmation_state.request(
      "Merge Folders?",
      name + " holds " + merged + ", already in the workspace. Merge " +
          (inside.size() == 1 ? "it" : "them") + " into " + name +
          "?\n\nRatings and icons are kept.",
      "OK", std::move(scan));
#endif
}

#if defined(MEGATOY_PLATFORM_WEB)
void add_imported_folder(AppContext &ctx,
                         const platform::web::FolderImportResult &result,
                         const std::string &failure) {
  if (result.cancelled) {
    return;
  }
  if (!result.ok) {
    megatoy::status::error(failure + result.error);
    return;
  }
  if (!ctx.services.preference_manager.add_workspace_folder(result.path)) {
    megatoy::status::warning("\"" + result.folder_name +
                             "\" is already in the workspace.");
    return;
  }
  ctx.services.patch_session.sync_workspace();
  megatoy::status::success(platform::import_pipeline::import_summary(
      result.folder_name, result.file_count,
      result.filtered_count + result.validation_failures.size()));
}
#endif

} // namespace app
