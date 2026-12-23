#include "patch_entry_actions.hpp"
#include "patches/filename_utils.hpp"

#include "patch_session.hpp"

namespace patches {

std::string entry_stem(const PatchEntry &entry) {
  const bool bank_instrument =
      !entry.source_relative_path.empty() && entry.container_item_id.empty();
  if (bank_instrument) {
    const auto sanitized = sanitize_filename(entry.name);
    if (!sanitized.empty()) {
      return sanitized;
    }
  }
  return entry.full_path.stem().string();
}

EntryMenuActions entry_menu_actions(const PatchSession &session,
                                    const PatchEntry &entry, bool web,
                                    bool protected_folder,
                                    bool allow_remove_folder) {
  const auto &repository = session.repository();
  EntryMenuActions actions;
  actions.is_current = !entry.is_directory &&
                       source_of(entry) == session.active_document().source();
  const bool is_patch = !entry.is_directory;
  // A bank lists instruments like a folder, but cannot take new files.
  const bool writable_folder = entry.is_directory && entry.format.empty() &&
                               session.can_create_patch_in(entry.full_path);
  actions.create_patch = writable_folder;
  actions.create_folder = writable_folder;
  actions.save_current = actions.is_current &&
                         session.can_save_in_place(session.active_document());
  actions.save_enabled = session.is_modified();
  actions.download_folder = entry.is_directory && web;
  actions.download_patch = is_patch && web;
  actions.save_to_storage = actions.is_current && web;
  actions.save_as = actions.is_current && !web;
  actions.duplicate = is_patch && !actions.is_current;
  actions.rate = is_patch && repository.can_edit_metadata(entry);
  actions.reveal = !web;
  actions.rename = !protected_folder && repository.can_rename_patch(entry);
  actions.delete_patch = repository.can_delete_patch(entry);
  actions.remove_folder = allow_remove_folder && !protected_folder;
  return actions;
}

} // namespace patches
