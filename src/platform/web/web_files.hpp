#pragma once

#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace platform::web {

/**
 * Which of the files the browser hands over are read, and where each goes.
 * A folder's entries are paths that start with the folder's name, and its
 * patch metadata is read too; loose files are names, each put in a folder of
 * its own.
 */
class FileScan {
public:
  enum Decision : unsigned char { Leave = 0, StageEmpty = 1, Read = 2 };

  explicit FileScan(bool folder) : folder_(folder) {}

  /// One Decision per entry of `names`: `count` entries separated by '\0'.
  /// Valid until the next call.
  const unsigned char *decide(std::string_view names, std::size_t count);

  /// Where each entry not left goes, relative, in the order decided.
  std::vector<std::filesystem::path> &paths() { return paths_; }
  /// Folder entries no format reads; loose files with no usable name.
  std::size_t left() const { return left_; }
  /// The first part of the first entry: the folder's name.
  const std::string &folder_name() const { return folder_name_; }

private:
  Decision decide_one(std::string_view name);

  bool folder_;
  std::size_t entries_ = 0;
  std::size_t left_ = 0;
  std::string folder_name_;
  std::vector<std::filesystem::path> paths_;
  std::vector<unsigned char> decisions_;
};

/// Sets up the page's side of reading files the browser hands over. Safe to
/// call more than once.
void install_web_files();

/**
 * Ask for files from the user's disk with the browser's file picker.
 *
 * The chosen files are read into scratch storage, and `on_files` gets their
 * paths from deliver_staged_files on a later frame; the scratch copies are
 * removed once it returns. It is not called if the user cancels.
 */
void import_files(
    std::function<void(const std::vector<std::filesystem::path> &)> on_files);

/// Where files dropped onto the page outside a folder go.
struct FileDropHandler {
  /// While they are read, often enough to keep a drag held for them alive.
  std::function<void()> reading;
  /// Their paths in scratch storage once all are read; none if none could
  /// be. They stay until the next drop.
  std::function<void(const std::vector<std::filesystem::path> &)> dropped;
};
void set_file_drop_handler(FileDropHandler handler);

/// Hands on the files read since the last frame. Called once a frame, before
/// a drag from outside is carried.
void deliver_staged_files();

} // namespace platform::web

#endif
