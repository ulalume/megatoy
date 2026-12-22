#pragma once

#include "patches/patch_repository.hpp"
#include "platform/std_file_system.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"
#include "workspace/workspace.hpp"

#include <filesystem>
#include <string>

inline patches::PatchEntry entry_at(const patches::PatchRepository &repository,
                                    const std::filesystem::path &path) {
  const auto *found = repository.find_by_full_path(path);
  CHECK(found != nullptr);
  return *found;
}

inline std::string relative_of(const patches::PatchRepository &repository,
                               const std::filesystem::path &path) {
  return repository.to_relative_path(path).generic_string();
}

/// Workspace writability is cached policy; OS permissions differ.
inline void set_read_only(const megatoy::workspace::Workspace &workspace,
                          const std::filesystem::path &folder) {
  const auto *found = workspace.find(folder);
  CHECK(found != nullptr);
  const_cast<megatoy::workspace::Folder *>(found)->writable = false;
}

/// One workspace folder, for a test to fill before it opens the repository.
struct Library {
  TempDir root;
  std::filesystem::path folder = root / "library";
  platform::StdFileSystem file_system;
  megatoy::workspace::Workspace workspace;

  Library() { std::filesystem::create_directories(folder); }

  patches::PatchRepository open() {
    CHECK(workspace.add(folder));
    return patches::PatchRepository(file_system, workspace);
  }
};
