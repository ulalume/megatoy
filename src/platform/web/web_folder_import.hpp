#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

namespace platform::web {

/// A folder of the user's, copied into browser storage.
struct ImportedFolder {
  /// Its own name; `path` may have had to take another.
  std::string name;
  std::filesystem::path path;
  std::size_t file_count = 0;
  std::size_t skipped_count = 0;
};

/**
 * Gets the page ready to import folders: the one import_folder() asks for, and
 * those dropped onto it. A drop of files goes to set_file_drop_handler()'s
 * handler, and one of text to SDL.
 *
 * No browser lets a page go on using a folder of the disk, so each is copied
 * under `root`, and `on_imported` gets the copy on a later frame. The user is
 * told here of what fails.
 */
void install_folder_import(
    const std::filesystem::path &root,
    std::function<void(const ImportedFolder &)> on_imported);

/// Asks for a folder with the browser's picker.
void import_folder();

/// A folder chosen or dropped, while the browser lists its files.
struct FolderSelectionProgress {
  /// The picker is open, or the browser still reads the folder chosen there.
  bool waiting = false;
  std::uint64_t scanned = 0;
  /// 0 while a dropped folder's files are still being found.
  std::uint64_t total = 0;
};

/// Null when there is none to show.
const FolderSelectionProgress *folder_selection_progress();
/// Out of sight until the browser has the files: nothing here can close its
/// picker, and another opened meanwhile would only queue behind it.
void dismiss_folder_selection();
void cancel_folder_selection();

struct FolderImportProgress {
  enum class Phase { Confirming, Copying, Validating, Saving };

  Phase phase = Phase::Confirming;
  std::string folder_name;
  std::size_t files = 0;
  std::size_t total_files = 0;
  std::uint64_t bytes = 0;
  std::uint64_t total_bytes = 0;
  /// The folder's files that are none of megatoy's.
  std::size_t unrelated_files = 0;
  /// Of browser storage; none where the browser does not tell.
  std::optional<std::uint64_t> bytes_left;
  bool cancelled = false;
};

/// Null when no folder is being imported.
const FolderImportProgress *folder_import_progress();
/// Checks some of the files copied. Called once a frame.
void advance_folder_import();
/// Answers Phase::Confirming.
void decide_folder_import(bool proceed);
void cancel_folder_import();

} // namespace platform::web
