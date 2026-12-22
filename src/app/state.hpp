#pragma once

#include "app/input_state.hpp"
#include "formats/patch_registry.hpp"
#include "patches/document_confirmation.hpp"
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

  /// The document whose editor window is brought to the front next frame.
  std::optional<patches::DocumentId> reveal_document;
  /// Shared by every document, so an operator can be carried across.
  ym2612::OperatorClipboard operator_clipboard;
  /// What the file of a document with unsaved changes holds after it was
  /// written outside megatoy, until the user picks one.
  std::map<patches::DocumentId, ym2612::Patch> disk_versions;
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

  using ConfirmationState = patches::ConfirmationState;
  ConfirmationState confirmation_state;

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

    /// Whether a folder being added may take in the ones inside it.
    void request_merge_folders(std::string dialog_message,
                               std::function<void()> confirm_action) {
      request("Merge Folders?", std::move(dialog_message), "OK",
              std::move(confirm_action));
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

  /**
   * The "New Patch" prompt: a name and the format to write it in.
   *
   * Its own state rather than TextPromptState's, whose single control is the
   * text field. The formats are captured when the prompt is requested, from
   * the one list of writable formats the registry keeps.
   */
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
  };

  /**
   * The tree's "Duplicate": the copy waits here for the dialog that names it.
   *
   * The patch is held rather than reloaded, so the copy is the one that was
   * clicked however the tree changes meanwhile. Unused where a native save
   * dialog does the asking.
   */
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
