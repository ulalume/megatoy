#include "workspace/workspace.hpp"

#include "core/files.hpp"
#include "platform/system_text.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <system_error>
#include <utility>

namespace megatoy::workspace {

namespace fs = std::filesystem;

namespace {

void probe(Folder &folder) {
  std::error_code ec;
  const auto status = fs::status(folder.path, ec);
  folder.available = fs::is_directory(status);
  folder.writable =
      folder.available &&
      (status.permissions() & fs::perms::owner_write) != fs::perms::none;
}

Folder make_folder(const fs::path &path) {
  Folder folder;
  folder.path = files::normalize_path(path);
  folder.name = folder.path.filename().string();
  if (folder.name.empty()) {
    // A root path such as "/" has no filename component.
    folder.name = folder.path.string();
  }
  probe(folder);
  return folder;
}

/// Whether `path` lies strictly inside `folder`; both resolved already.
bool is_strictly_inside(const fs::path &path, const fs::path &folder) {
  return files::within(path, folder) && !files::within(folder, path);
}

/// The last `depth` folders above `path`, outermost first, each with a slash.
std::string folders_above(const fs::path &path, std::size_t depth) {
  std::vector<std::string> names;
  for (auto parent = path.parent_path();
       names.size() < depth && parent.has_relative_path();
       parent = parent.parent_path()) {
    names.push_back(parent.filename().generic_string());
  }
  std::string joined;
  for (auto name = names.rbegin(); name != names.rend(); ++name) {
    joined += *name + "/";
  }
  return joined;
}

} // namespace

std::string Workspace::telling_parents(const Folder &folder) const {
  std::vector<const Folder *> others;
  for (const auto &other : folders_) {
    if (other.path != folder.path && other.name == folder.name) {
      others.push_back(&other);
    }
  }
  if (others.empty()) {
    return {};
  }
  // Paths are distinct, so enough folders above always tell them apart.
  const auto taken = [&](std::size_t levels) {
    const auto parents = folders_above(folder.path, levels);
    return std::any_of(others.begin(), others.end(), [&](const Folder *other) {
      return folders_above(other->path, levels) == parents;
    });
  };
  const auto levels = static_cast<std::size_t>(
      std::distance(folder.path.begin(), folder.path.end()));
  std::size_t depth = 1;
  while (taken(depth) && depth < levels) {
    ++depth;
  }
  return folders_above(folder.path, depth);
}

std::string Workspace::display_name(const Folder &folder) const {
  return platform::composed(telling_parents(folder) + folder.name);
}

const Folder *Workspace::enclosing(const fs::path &path) const {
  const auto resolved = files::normalize_path(path);
  const Folder *outermost = nullptr;
  for (const auto &folder : folders_) {
    if (is_strictly_inside(resolved, folder.path) &&
        (outermost == nullptr ||
         is_strictly_inside(outermost->path, folder.path))) {
      outermost = &folder;
    }
  }
  return outermost;
}

std::vector<const Folder *> Workspace::enclosed_by(const fs::path &path) const {
  const auto resolved = files::normalize_path(path);
  std::vector<const Folder *> inside;
  for (const auto &folder : folders_) {
    if (is_strictly_inside(folder.path, resolved)) {
      inside.push_back(&folder);
    }
  }
  return inside;
}

bool Workspace::add(const fs::path &path) {
  Folder folder = make_folder(path);
  if (!folder.available || contains(folder.path) ||
      enclosing(folder.path) != nullptr) {
    return false;
  }
  folders_.push_back(std::move(folder));
  ++revision_;
  return true;
}

bool Workspace::remove(const fs::path &path) {
  const auto *folder = find(path);
  if (folder == nullptr) {
    return false;
  }
  folders_.erase(folders_.begin() + (folder - folders_.data()));
  ++revision_;
  return true;
}

bool Workspace::reorder(std::size_t from, std::size_t to) {
  if (from >= folders_.size() || to >= folders_.size() || from == to) {
    return false;
  }
  Folder moved = std::move(folders_[from]);
  folders_.erase(folders_.begin() + static_cast<std::ptrdiff_t>(from));
  folders_.insert(folders_.begin() + static_cast<std::ptrdiff_t>(to),
                  std::move(moved));
  ++revision_;
  return true;
}

const Folder *Workspace::find(const fs::path &path) const {
  const auto resolved = files::normalize_path(path);
  for (const auto &folder : folders_) {
    if (folder.path == resolved) {
      return &folder;
    }
  }
  return nullptr;
}

bool Workspace::rename(const fs::path &from, const fs::path &to) {
  const auto it =
      std::find_if(folders_.begin(), folders_.end(),
                   [&](const Folder &folder) { return folder.path == from; });
  if (it == folders_.end()) {
    return false;
  }
  if (const auto *taken = find(to); taken != nullptr && taken != &*it) {
    return false;
  }

  Folder renamed = make_folder(to);
  renamed.available = true;
  renamed.writable = it->writable;
  *it = std::move(renamed);
  ++revision_;
  return true;
}

const Folder *Workspace::owner_of(const fs::path &path) const {
  const auto resolved = files::normalize_path(path);
  const Folder *owner = nullptr;
  for (const auto &folder : folders_) {
    // Folders can be nested until the session folds them together.
    if (files::within(resolved, folder.path) &&
        (owner == nullptr ||
         folder.path.native().size() > owner->path.native().size())) {
      owner = &folder;
    }
  }
  return owner;
}

std::optional<fs::path> Workspace::default_save_folder() const {
  for (const auto &folder : folders_) {
    if (folder.available && folder.writable) {
      return folder.path;
    }
  }
  return std::nullopt;
}

void Workspace::set_paths(const std::vector<fs::path> &paths) {
  folders_.clear();
  for (const auto &path : paths) {
    if (Folder folder = make_folder(path); !contains(folder.path)) {
      folders_.push_back(std::move(folder));
    }
  }
  ++revision_;
}

std::vector<fs::path> Workspace::paths() const {
  std::vector<fs::path> result;
  result.reserve(folders_.size());
  for (const auto &folder : folders_) {
    result.push_back(folder.path);
  }
  return result;
}

bool Workspace::refresh() {
  bool changed = false;
  for (auto &folder : folders_) {
    const std::pair before(folder.available, folder.writable);
    probe(folder);
    changed |= before != std::pair(folder.available, folder.writable);
  }
  if (changed) {
    ++revision_;
  }
  return changed;
}

} // namespace megatoy::workspace
