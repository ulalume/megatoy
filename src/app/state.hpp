#pragma once

#include "app/input_state.hpp"
#include "app/operator_selection.hpp"
#include "formats/patch_io.hpp"
#include "patches/patch_document.hpp"
#include "patches/patch_metadata.hpp"
#include "preferences/preference_manager.hpp"
#include "ym2612/operator_edit.hpp"
#include "ym2612/patch.hpp"
#include <chrono>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

/// What the app keeps besides its services: the settings, what it was asked
/// to show and what the dialogs it was asked for need.
struct AppState {
  /// As the views change them; saved after each frame.
  PreferenceManager::UIPreferences prefs;
  InputState input_state;
  std::vector<std::string> connected_midi_inputs;

  /// The app closes before the next frame, or first asks about unsaved
  /// changes.
  bool exit_requested = false;

  bool open_add_folder_dialog = false;
  /// Raised to bring up Preferences on its Sound tab.
  bool open_sound_preferences = false;
  bool open_preferences = false;
  bool open_change_log = false;

  /// The patch platform::host::current_patch_changed() last had.
  std::optional<ym2612::Patch> told_patch;
  /// The document whose editor window is brought to the front next frame.
  std::optional<patches::DocumentId> reveal_document;
  /// The operators picked in each document, as app::operator_edit() gives
  /// them.
  std::map<patches::DocumentId, app::OperatorEdit> operator_edits;
  /// Shared by every document, so an operator can be carried across.
  ym2612::OperatorClipboard operator_clipboard;
  std::chrono::steady_clock::time_point next_workspace_check{};

  struct DropState {
    bool show_picker_for_multiple_instruments = false;
    std::filesystem::path pending_instruments_path;
    std::vector<ym2612::Patch> instruments;
    int selected_instrument = 0;
    /// Where a dropped file's patch goes.
    using ApplyPatch = std::function<void(const ym2612::Patch &,
                                          const std::filesystem::path &)>;
    /// Where the instrument picked goes.
    ApplyPatch apply;
  } drop_state;

  /// The question about unsaved changes, before a document or the app closes.
  struct ConfirmationState {
    bool show_unsaved_changes_dialog = false;
    std::string dialog_message;
    enum class Operation {
      Close,
      Exit,
    } operation = Operation::Exit;
    /// The document Save saves: the one a Close is about, or the only changed
    /// one of an Exit when it has a file to go to. 0 offers no Save.
    patches::DocumentId pending_document = 0;
  } confirmation_state;

  struct DangerConfirmationState {
    bool requested = false;
    std::string title;
    std::string message;
    std::string confirm_label;
    std::function<void()> on_confirm;

    void request(std::string dialog_title, std::string dialog_message,
                 std::string button_label,
                 std::function<void()> confirm_action) {
      requested = true;
      title = std::move(dialog_title);
      message = std::move(dialog_message);
      confirm_label = std::move(button_label);
      on_confirm = std::move(confirm_action);
    }

    void clear() {
      requested = false;
      title.clear();
      message.clear();
      confirm_label.clear();
      on_confirm = {};
    }
  } danger_confirmation_state;

  struct TextPromptState {
    bool requested = false;
    std::string title;
    std::string label;
    std::string buffer;
    std::string confirm_label;
    std::function<void(const std::string &)> on_confirm;
    std::function<std::string(const std::string &)> validator;

    void
    request(std::string dialog_title, std::string input_label,
            std::string initial_value, std::string button_label,
            std::function<void(const std::string &)> confirm_action,
            std::function<std::string(const std::string &)> validate = {}) {
      requested = true;
      title = std::move(dialog_title);
      label = std::move(input_label);
      buffer = std::move(initial_value);
      confirm_label = std::move(button_label);
      on_confirm = std::move(confirm_action);
      validator = std::move(validate);
    }

    void clear() {
      requested = false;
      title.clear();
      label.clear();
      buffer.clear();
      confirm_label.clear();
      on_confirm = {};
      validator = {};
    }
  } text_prompt_state;

  /// The "New Patch" prompt: a name and the format to write it in.
  struct NewPatchPromptState {
    bool requested = false;
    std::filesystem::path folder;
    std::string name;
    std::string extension;
    std::vector<formats::SaveFormatInfo> formats;
    std::function<void(const std::string &name, const std::string &extension)>
        on_confirm;

    void request(std::filesystem::path target_folder,
                 std::vector<formats::SaveFormatInfo> save_formats,
                 std::function<void(const std::string &, const std::string &)>
                     confirm_action) {
      requested = true;
      folder = std::move(target_folder);
      name.clear();
      formats = std::move(save_formats);
      extension = formats.empty() ? std::string{} : formats.front().extension;
      on_confirm = std::move(confirm_action);
    }

    void clear() {
      requested = false;
      folder.clear();
      name.clear();
      extension.clear();
      formats.clear();
      on_confirm = {};
    }
  } new_patch_prompt_state;

  /// The name, format and folder a patch is saved with, asked for in a dialog
  /// where the system has none.
  struct PatchSaveDialogState {
    /// Raised to open the dialog; the renderer takes it from there.
    bool requested = false;
    bool open = false;
    std::string stem;
    std::string extension;
    std::filesystem::path folder;
    /// A file of that name is there and gives way to the patch.
    bool overwrites = false;
  };

  /// The tree's "Duplicate": the copy waits here for the dialog that names it,
  /// where the system has none. It is the patch as it was when clicked.
  struct PatchDuplicateState {
    PatchSaveDialogState dialog;
    ym2612::Patch patch;
    std::optional<patches::PatchMetadata> metadata;
  } patch_duplicate_state;

  /// Save As of the active document: the native dialog, or on the web a menu
  /// that leads to `dialog` or a download.
  struct SaveAsState {
    bool requested = false;
    /// The web's dialog without its menu.
    bool to_storage_requested = false;
    PatchSaveDialogState dialog;
  } save_as_state;
};
