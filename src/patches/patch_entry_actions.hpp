#pragma once

#include "patch_repository.hpp"

namespace patches {

class PatchSession;

/// What an entry's context menu offers.
struct EntryMenuActions {
  bool is_current = false;
  bool create_patch = false;
  bool create_folder = false;
  bool save_current = false;
  bool save_enabled = false;
  bool download_folder = false;
  bool download_patch = false;
  bool save_to_storage = false;
  bool save_as = false;
  bool duplicate = false;
  bool rate = false;
  bool reveal = false;
  bool rename = false;
  bool delete_patch = false;
  bool remove_folder = false;
};

/// The name a copy or a download starts from: the file's own stem, or the
/// instrument's name inside a bank, which has no file of its own.
std::string entry_stem(const PatchEntry &entry);

/// `web` where there is no file manager and patches are downloaded. A
/// `protected_folder` keeps its name and its place in the workspace.
EntryMenuActions entry_menu_actions(const PatchSession &session,
                                    const PatchEntry &entry, bool web,
                                    bool protected_folder,
                                    bool allow_remove_folder);

} // namespace patches
