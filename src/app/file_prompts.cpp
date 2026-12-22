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
#include "patches/chosen_workspace_folder.hpp"
#endif

#include <filesystem>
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

void add_workspace_folder(AppContext &ctx, const std::filesystem::path &folder,
                          std::function<void()> added) {
  auto &preferences = ctx.services.preference_manager;
#if defined(MEGATOY_PLATFORM_WEB)
  if (preferences.add_workspace_folder(folder)) {
    added();
  } else {
    megatoy::status::warning("\"" + folder.filename().string() +
                             "\" is already in the workspace.");
  }
#else
  patches::add_chosen_workspace_folder(
      preferences, folder, std::move(added),
      [&ctx](const std::string &message, std::function<void()> proceed) {
        ctx.state.danger_confirmation_state.request_merge_folders(
            message, std::move(proceed));
      });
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
