#pragma once

#include "patches/patch_document.hpp"
#include <filesystem>
#include <string>
#include <vector>

namespace patches {

/// Where a rename or a move took a file, or a folder with the files in it.
struct Relocation {
  struct Item {
    std::string from;
    std::string to;
    std::string name;
  };

  std::filesystem::path from;
  std::filesystem::path to;
  /// The patches of a renamed bank that are called after it.
  std::vector<Item> items;

  /// Gives `snapshot` the place its file has now, and the name where that
  /// comes from the file. False when its file stayed where it was.
  bool apply(PatchDocument::Snapshot &snapshot) const;
};

} // namespace patches
