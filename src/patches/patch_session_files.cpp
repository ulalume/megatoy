#include "patch_session.hpp"

#include "core/files.hpp"
#include "formats/patch_io.hpp"
#include "patches/patch_display.hpp"
#include "patches/patch_write.hpp"
#include "platform/platform_config.hpp"
#include <utility>

namespace patches {

std::optional<std::filesystem::path>
PatchSession::writable_source_folder(const PatchDocument &document) const {
  if (document.source().file.empty()) {
    return std::nullopt;
  }
  const auto folder = document.source().file.parent_path();
  if (const auto *owner = preferences_.workspace().owner_of(folder)) {
    return owner->writable ? std::optional(folder) : std::nullopt;
  }
  if (platform::is_web()) {
    // A file dropped on the page is a copy that goes away with it.
    return std::nullopt;
  }
  // A file opened from elsewhere is the user's own; the presets are the app's.
  return megatoy::files::within(folder,
                                directories_.paths().builtin_presets_root)
             ? std::nullopt
             : std::optional(folder);
}

std::string PatchSession::path_label(const std::filesystem::path &path) const {
  return display_preset_path(repository_->display_path(
      repository_->to_relative_path(path).generic_string()));
}

SaveResult PatchSession::save_current_patch() {
  auto &document = active_document();
  if (!can_save_in_place(document)) {
    return save_as();
  }
  const auto file = document.source().file;
  auto patch = written_patch();
  patch.name = file.stem().string();
  if (!formats::write_patch(patch, file, file)) {
    return SaveResult::error("Failed to write " + path_label(file));
  }
  document.patch().name = patch.name;
  document.mark_as_clean();
  remember_disk_time(document);
  repository_->changed();
  // A package has a new latest version.
  set_source(document, {file, {}});
  return SaveResult::success(file);
}

void PatchSession::set_save_path_prompt(SavePathPrompt prompt) {
  save_path_prompt_ = std::move(prompt);
}

SaveResult PatchSession::save_as(const SaveAsRequest &request) {
  std::string stem = request.stem.empty() ? current_patch().name : request.stem;
  stem = sanitize_filename(stem.empty() ? "patch" : stem);

  // The copy takes the metadata of the patch it was opened from.
  std::shared_ptr<const PatchMetadata> source_metadata;
  if (const auto *source = document_entry(active_document())) {
    source_metadata = source->metadata;
  }
  const auto source_file = active_document().source().file;

  std::filesystem::path written;
  if (!request.folder.empty() || !save_path_prompt_) {
    const auto folder =
        request.folder.empty()
            ? preferences_.workspace().default_save_folder().value_or("")
            : request.folder;
    const auto result = repository_->save_patch_in(
        folder, written_patch(), stem, request.overwrite, request.extension,
        source_metadata, source_file);
    if (result.is_duplicated()) {
      return result;
    }
    if (!result.is_success()) {
      return SaveResult::error(request.folder.empty()
                                   ? "No writable patch folder is available."
                                   : "Cannot write into \"" +
                                         folder.filename().string() + "\".");
    }
    written = result.path;
  } else {
    // Start in the folder the patch came from when that folder is writable,
    // otherwise wherever the user last saved something.
    const auto start_directory =
        writable_source_folder(active_document())
            .value_or(preferences_.last_save_directory());
    const auto formats = save_formats();
    auto answer =
        save_path_prompt_({start_directory, stem, formats, request.extension});
    if (answer.status == SavePathAnswer::Status::Cancelled) {
      return SaveResult::cancelled();
    }
    if (answer.status != SavePathAnswer::Status::Chosen) {
      return SaveResult::error("Failed to save patch");
    }

    written =
        with_save_extension(std::move(answer.path), formats, request.extension);
    auto patch = written_patch();
    patch.name = written.stem().string();
    if (!formats::write_patch(patch, written, source_file)) {
      return SaveResult::error("Failed to write " + path_label(written));
    }
    preferences_.set_last_save_directory(written.parent_path());
    if (written != source_file) {
      repository_->copy_patch_metadata(source_metadata, written);
    }
    repository_->refresh();
  }

  // Read back, so the editor holds what the format kept.
  const auto loaded = formats::load_patch_from_file(written);
  auto &document = active_document();
  if (loaded.status == formats::PatchLoadStatus::Success &&
      loaded.patches.size() == 1) {
    assign_patch(document, loaded.patches.front(), {written, {}});
  } else {
    document.patch().name = written.stem().string();
    set_source(document, {written, {}});
    document.mark_as_clean();
    remember_disk_time(document);
  }
  // In a bank or package the browser lists the patch below the file.
  if (const auto *entry = repository_->find_entry(document.source())) {
    set_source(document, source_of(*entry));
  }
  return SaveResult::success(written);
}

bool PatchSession::can_create_patch_in(
    const std::filesystem::path &folder) const {
  const auto *owner = preferences_.workspace().owner_of(folder);
  // writable is only ever set on a folder that is also available.
  return owner != nullptr && owner->writable;
}

SaveResult PatchSession::create_patch_in(const std::filesystem::path &folder,
                                         const std::string &stem,
                                         std::string_view extension) {
  if (!can_create_patch_in(folder)) {
    return SaveResult::error("Cannot write into \"" +
                             folder.filename().string() + "\".");
  }
  if (const auto problem = new_patch_name_error(stem, extension, folder);
      !problem.empty()) {
    return SaveResult::error(problem);
  }

  const auto target = append_extension_if_missing(folder / stem, extension);
  auto patch = default_patch();
  // The filename is the patch's name, the same rule Save As follows.
  patch.name = target.stem().string();
  if (!formats::write_patch(patch, target)) {
    return SaveResult::error("Failed to write " + path_label(target));
  }

  repository_->changed();

  // Selecting it is the browser's own path, so a container format lands on
  // the instrument inside it just as a click would. If the refreshed tree
  // does not have it, the file still exists -- open it directly rather than
  // leave the editor on the previous patch.
  if (!open_path(target, /*pinned=*/true)) {
    place_document(patch, {target, {}}, /*pinned=*/true);
  }
  return SaveResult::success(target);
}

SaveResult PatchSession::create_folder_in(const std::filesystem::path &parent,
                                          const std::string &name) {
  if (!can_create_patch_in(parent)) {
    return SaveResult::error("Cannot write into \"" +
                             parent.filename().string() + "\".");
  }
  if (const auto problem = new_folder_name_error(name, parent);
      !problem.empty()) {
    return SaveResult::error(problem);
  }

  const auto target = parent / name;
  std::error_code error;
  if (!std::filesystem::create_directory(target, error)) {
    return SaveResult::error("Could not create \"" + name + "\".");
  }

  repository_->changed();
  return SaveResult::success(target);
}

std::vector<formats::SaveFormatInfo> PatchSession::save_formats() const {
  return formats::save_formats();
}

bool PatchSession::can_save_in_place(const PatchDocument &document) const {
  return writable_source_folder(document) &&
         patches::can_overwrite_in_place(document.source().file);
}

} // namespace patches
