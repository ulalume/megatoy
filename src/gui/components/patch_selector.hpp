#pragma once

struct ImGuiDockNode;

#include "patches/patch_repository.hpp"
#include "patches/patch_session.hpp"
#include "preferences/preference_manager.hpp"
#include <filesystem>
#include <functional>
#include <imgui.h>
#include <optional>
#include <string>
#include <vector>

namespace ui {

enum class PendingMenuAction { SaveCurrent };

struct PendingRating {
  std::string relative_path;
  int stars = 0;
};

struct PendingIcon {
  std::string relative_path;
  std::string icon;
};

/// Drag payload of a browser entry: its repository-relative path.
inline constexpr const char *kPatchEntryPayload = "MEGATOY_PATCH_ENTRY";

struct PatchSelectorContext {
  patches::PatchRepository &repository;
  patches::PatchSession &session;
  PreferenceManager::UIPreferences &prefs;
  /// Open an entry in the editor; `pinned` keeps it open rather than
  /// previewing it.
  std::function<void(const patches::PatchEntry &, bool pinned)> open_patch;
  std::function<void(const std::filesystem::path &)> reveal_in_file_manager;
  std::function<void(const patches::PatchEntry &)> download_entry;
  /// Download one entry's patch in the named format. Absent where there is
  /// nowhere to download to.
  std::function<void(const patches::PatchEntry &, const std::string &)>
      download_patch_entry;
  /// The same for the editor's patch, which may differ from its file.
  std::function<void(const std::string &)> download_current_patch;
  std::function<void()> save_current_patch;
  std::function<void()> save_current_patch_as;
  /// Where Save As has no file dialog to open: the browser's own dialog.
  std::function<void()> save_current_patch_to_storage;
  /// True when the workspace has no folders, so the browser can offer to add
  /// one instead of showing an empty tree.
  bool workspace_is_empty = false;
  std::function<void()> add_folder;
  std::function<bool(const std::filesystem::path &)> folder_is_protected;
  std::function<void(const std::filesystem::path &)> remove_folder;
  std::function<void(const patches::PatchEntry &)> rename_patch;
  std::function<void(const patches::PatchEntry &)> delete_patch;
  /// Move an entry into a folder.
  std::function<void(const patches::PatchEntry &, const patches::PatchEntry &)>
      move_patch;
  /// Copy an entry into a folder.
  std::function<void(const patches::PatchEntry &, const patches::PatchEntry &)>
      copy_patch;
  /// Copy files from outside into a folder.
  std::function<void(const std::vector<std::filesystem::path> &,
                     const patches::PatchEntry &)>
      copy_files_in;
  /// Copy the entry's patch to a new file, leaving the editor alone.
  std::function<void(const patches::PatchEntry &)> duplicate_patch;
  /// Ask for a new patch in this folder. Only offered on a folder the
  /// session says it can write into.
  std::function<void(const std::filesystem::path &)> create_patch_in;
  /// Ask for a new folder in this folder. Offered where create_patch_in is.
  std::function<void(const std::filesystem::path &)> create_folder_in;
  std::optional<std::filesystem::path> pending_remove_folder;
  std::optional<PendingMenuAction> pending_menu_action;
  std::optional<PendingRating> pending_rating;
  std::optional<PendingIcon> pending_icon;
  /// The entry whose icon its menu's Icon... asked to pick, by path.
  std::optional<std::string> pending_icon_picker;
  /// The entry its menu's Duplicate... asked to copy, by path.
  std::optional<std::string> pending_duplicate;
  /// A drop in the tree, carried out once the tree is no longer being drawn.
  std::function<void()> pending_drop;
  /// The app's menu button, `size` square at the cursor; absent where the
  /// menus are in the system's menu bar.
  std::function<void(float size)> menu_button;
  /// The same at the left of a dock's tabs, while the library is folded or
  /// closed.
  std::function<void(ImGuiDockNode *node)> menu_tab_button;
};

void render_patch_selector(const char *title, PatchSelectorContext &context);

} // namespace ui
