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
#include <memory>
#include <optional>
#include <string>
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
  /// Raised to bring up Settings on its Sound page.
  bool open_sound_settings = false;
  bool open_settings = false;
  bool open_about = false;
  bool open_change_log = false;

  /// The patch the page's address last had, and where it came from.
  std::optional<ym2612::Patch> told_patch;
  patches::PatchSource told_source;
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

  // Each of the questions below is asked by assigning it. Its dialog takes it
  // out once it is answered; `shown` is for the dialog alone.

  /// Something to confirm before it is done.
  struct DangerConfirmation {
    std::string title;
    std::string message;
    std::string confirm_label;
    std::function<void()> on_confirm;
    bool shown = false;
  };
  std::optional<DangerConfirmation> danger_confirmation;

  struct TextPrompt {
    std::string title;
    std::string label;
    std::string text;
    std::string confirm_label;
    std::function<void(const std::string &)> on_confirm;
    /// Says what is wrong with a text; empty when nothing is.
    std::function<std::string(const std::string &)> validator;
    bool shown = false;
  };
  std::optional<TextPrompt> text_prompt;

  /// The "New Patch" prompt: a name and the format to write it in.
  struct NewPatchPrompt {
    std::filesystem::path folder;
    std::vector<formats::SaveFormatInfo> formats;
    std::string extension;
    std::function<void(const std::string &name, const std::string &extension)>
        on_confirm;
    std::string name;
    bool shown = false;
  };
  std::optional<NewPatchPrompt> new_patch_prompt;

  /// The name, format and folder a patch is saved with, asked for in a dialog
  /// where the system has none.
  struct PatchSaveRequest {
    std::string stem;
    std::string extension;
    std::filesystem::path folder;
    /// A file of that name is there and gives way to the patch.
    bool overwrites = false;
    bool shown = false;
  };

  /// The tree's "Duplicate": the copy waits here for the dialog that names it,
  /// where the system has none. It is the patch as it was when clicked.
  struct PatchDuplicateState {
    std::optional<PatchSaveRequest> dialog;
    ym2612::Patch patch;
    std::filesystem::path source;
    std::shared_ptr<const patches::PatchMetadata> metadata;
  } patch_duplicate_state;

  /// Save As of the active document: the native dialog, or on the web a menu
  /// that leads to `dialog` or a download.
  struct SaveAsState {
    bool requested = false;
    std::optional<PatchSaveRequest> dialog;
  } save_as_state;
};
