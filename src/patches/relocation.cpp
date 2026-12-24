#include "patches/relocation.hpp"

#include "core/files.hpp"
#include "formats/patch_io.hpp"

#include <algorithm>

namespace patches {

bool Relocation::apply(PatchDocument::Snapshot &snapshot) const {
  auto &[file, item] = snapshot.source;
  if (!megatoy::files::within(file, from)) {
    return false;
  }
  const auto rename = [&snapshot](const std::string &name) {
    snapshot.patch.name = snapshot.original_patch.name = name;
  };
  const auto old_stem = file.stem();
  file = file == from ? to : to / file.lexically_relative(from);

  const auto renamed =
      std::find_if(items.begin(), items.end(),
                   [&](const auto &each) { return each.from == item; });
  if (renamed != items.end()) {
    item = renamed->to;
    rename(renamed->name);
  } else if (file.stem() != old_stem &&
             // An instrument of a bank has a name of its own; a package is one
             // patch.
             (!formats::holds_several_patches(file) ||
              formats::lowercase_extension(file) == ".ginpkg")) {
    rename(file.stem().string());
  }
  return true;
}

} // namespace patches
