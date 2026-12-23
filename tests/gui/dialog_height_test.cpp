// A dialog's warning comes and goes as its field is typed into; the dialog
// keeps its height through it.

#include "gui/components/confirmation_dialog.hpp"
#include "support/app_ui.hpp"
#include "support/headless_imgui.hpp"

#include <filesystem>
#include <imgui_internal.h>
#include <optional>
#include <string>

namespace {

struct Dialogs {
  App app;
  AppUi window{app};
  std::optional<AppState::TextPrompt> &text_prompt = app.state.text_prompt;
  std::optional<AppState::NewPatchPrompt> &new_patch =
      app.state.new_patch_prompt;

  /// The open dialog's height, once it has settled.
  float height() {
    for (int frame = 0; frame < 4; ++frame) {
      ImGui::NewFrame();
      ui::render_confirmation_dialog(window.context);
      ImGui::EndFrame();
    }
    CHECK(!GImGui->OpenPopupStack.empty());
    const ImGuiWindow *window = GImGui->OpenPopupStack.back().Window;
    CHECK(window != nullptr);
    return window->Size.y;
  }
};

TEST_CASE("new patch dialog keeps its height") {
  HeadlessImGui gui;
  Dialogs dialogs;
  dialogs.new_patch = {std::filesystem::temp_directory_path(),
                       {{".dmp", "DefleMask Preset"}},
                       ".dmp",
                       {}};
  const float empty = dialogs.height();

  dialogs.new_patch->name = "lead";
  CHECK(dialogs.height() == empty);

  dialogs.new_patch->name = "le/ad";
  CHECK(dialogs.height() == empty);
}

TEST_CASE("text prompt keeps its height") {
  HeadlessImGui gui;
  Dialogs dialogs;
  dialogs.text_prompt = {
      "Rename", "Name", "lead", "Rename", {}, [](const std::string &value) {
        return value == "lead" ? std::string() : std::string("Not that.");
      }};
  const float accepted = dialogs.height();

  dialogs.text_prompt->text = "bass";
  CHECK(dialogs.height() == accepted);
}

} // namespace

