#include "save_controls.hpp"

#include "patch_session.hpp"

namespace patches {

SaveControls save_controls(const PatchSession &session,
                           const PatchDocument &document) {
  SaveControls controls;
  controls.saves_in_place = session.can_save_in_place(document);
  controls.save_enabled = !controls.saves_in_place || document.is_modified();
  controls.show_save_as = controls.saves_in_place;
  if (!controls.saves_in_place) {
    controls.save_label = "Save As...";
    controls.save_tooltip = "Choose a filename and format";
    return controls;
  }
  // Saving a .ginpkg adds a version rather than replacing the file.
  controls.save_label = lowercase_extension(document.path()) == ".ginpkg"
                            ? "Save Version"
                            : "Overwrite";
  if (!document.is_modified()) {
    controls.save_tooltip = "Patch is not modified";
  }
  return controls;
}

} // namespace patches
