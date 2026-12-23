#include "about_dialog.hpp"

#include "app/state.hpp"
#include "menu_rows.hpp"
#include "modal.hpp"

#include "embedded_assets_registry.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/image/picture.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_scale.hpp"
#include "platform/open_url.hpp"
#include "project_info.hpp"
#include "update/update_checker.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <future>
#include <imgui.h>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ui {
namespace {

struct License {
  const char *name;
  const char *license;
  /// Under licenses/, or nullptr when there is no text to show.
  const char *file;
  /// Shown in place of the text when there is none.
  const char *note = nullptr;
};

constexpr License kLicenses[] = {
    {"ymfm", "BSD-3-Clause", "ymfm-BSD-3-Clause.txt"},
    {"Nuked-OPN2", "LGPL-2.1+", "nuked-opn2-LGPL-2.1.txt"},
    {"libvgm resampler", "-", nullptr,
     "megatoy's resampler is derived from libvgm's emu/Resampler. The upstream "
     "repository declares no top-level license, and that file carries no "
     "license header.\n\nhttps://github.com/ValleyBell/libvgm"},
    {"Dear ImGui", "MIT", "imgui-MIT.txt"},
    {"SDL3", "zlib", "sdl3-zlib.txt"},
    {"nativefiledialog-extended", "zlib", "nativefiledialog-extended-zlib.txt"},
    {"RtMidi", "MIT", "rtmidi-MIT.txt"},
    {"nlohmann/json", "MIT", "nlohmann-json-MIT.txt"},
    {"kissfft", "BSD-3-Clause", "kissfft-BSD-3-Clause.txt"},
    {"efsw", "MIT", "efsw-MIT.txt"},
    {"curl", "curl", "curl-license.txt"},
    {"miniz", "MIT", "miniz-MIT.txt"},
    {"Font Awesome Free", "CC BY / OFL / MIT", "font-awesome-license.txt"},
    {"IconOven", "MIT", "iconoven-MIT.txt"},
    {"chord_detector", "MIT", "chord-detector-MIT.txt"},
    {"ym2612_format", "MIT", "ym2612-format-MIT.txt"},
    {"ym2612_eg", "MIT", "ym2612-eg-MIT.txt"},
    {"Built-in presets", "CC0 1.0", "presets-CC0.txt"},
};

/**
 * A license file with its hard line breaks taken out where they only wrapped
 * a long line, so it can be wrapped to the pane instead. A break stays after
 * a short line, before an indented or bulleted one, and around a rule.
 */
std::string unwrap(std::string_view text) {
  const auto has_letter = [](std::string_view line) {
    return std::any_of(line.begin(), line.end(),
                       [](unsigned char c) { return std::isalpha(c) != 0; });
  };
  const auto starts_block = [](std::string_view line) {
    if (line.empty()) {
      return true;
    }
    const unsigned char c = static_cast<unsigned char>(line.front());
    return std::isspace(c) != 0 || c == '-' || c == '*' || c == '#' ||
           std::isdigit(c) != 0;
  };

  std::string out;
  std::string_view previous;
  bool first = true;
  while (!text.empty()) {
    const size_t end = text.find('\n');
    std::string_view line = text.substr(0, end);
    text = end == std::string_view::npos ? std::string_view{}
                                         : text.substr(end + 1);
    if (!line.empty() && line.back() == '\r') {
      line.remove_suffix(1);
    }
    if (!first) {
      const bool joins = previous.size() >= 60 && has_letter(previous) &&
                         has_letter(line) && !starts_block(line);
      out += joins ? ' ' : '\n';
    }
    out += line;
    previous = line;
    first = false;
  }
  return out;
}

const std::string &license_text(int index) {
  static std::optional<std::string> texts[std::size(kLicenses)];
  auto &text = texts[index];
  if (!text) {
    const License &license = kLicenses[index];
    const auto &files = embedded_assets::resource_registry;
    if (license.file == nullptr) {
      text = license.note;
    } else if (const auto found =
                   files.find(std::string("licenses/") + license.file);
               found != files.end()) {
      const auto &file = found->second;
      text = unwrap({reinterpret_cast<const char *>(file.data), file.size});
    } else {
      text = "This license text is missing from the build.";
    }
  }
  return *text;
}

/// The narrowest the license text stands beside the list.
constexpr float kMinLicenseTextWidth = 240.0f;

struct AboutModalState {
  int selected_license = 0;
  /// Where the list and the text do not fit side by side, the text shown in
  /// the list's place.
  bool license_open = false;
  std::atomic<bool> quitting = false;
  /// Valid while a check for updates runs.
  std::future<update::UpdateCheckResult> check;
  std::optional<update::UpdateCheckResult> found;

  /// Dropping `check` waits for its end.
  ~AboutModalState() { quitting = true; }

  /// A check still running is kept, as dropping it would wait for its end.
  void reset() {
    selected_license = 0;
    license_open = false;
    found.reset();
  }
};

#if !defined(__EMSCRIPTEN__)
void render_update_check(AboutModalState &state) {
  ImGui::BeginDisabled(state.check.valid());
  if (ImGui::Button("Check for Updates")) {
    state.found.reset();
    state.check = std::async(std::launch::async, [&state] {
      return update::check_for_updates(megatoy::kVersionTag, state.quitting);
    });
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (state.check.valid()) {
    ImGui::TextUnformatted("Checking...");
  } else if (!state.found) {
    return;
  } else if (!state.found->success) {
    ImGui::TextColored(styles::color(styles::MegatoyCol::StatusError),
                       "Update check failed: %s",
                       state.found->error_message.c_str());
  } else if (!state.found->update_available) {
    ImGui::TextUnformatted("Up to date.");
  } else if (!state.found->release_url.empty() &&
             ImGui::TextLink(
                 ("New version available: " + state.found->latest_version)
                     .c_str())) {
    platform::open_url(state.found->release_url);
  }
}
#endif

void render_header(AboutModalState &state, bool &open_change_log) {
  const ImVec4 muted = styles::color(styles::MegatoyCol::TextMuted);
  // Stored at three times their drawn size, to stay sharp at up to three
  // device pixels per pixel.
  static const Picture icon = load_picture("images/app_icon_large.png");
  static const Picture logo = load_picture("images/text_logo.png");

  const float icon_size = ui::scale::px(64.0f);
  const float logo_height = ui::scale::px(32.0f);
  const float logo_width = logo.texture == ImTextureID{}
                               ? 0.0f
                               : logo_height * logo.size.x / logo.size.y;
  const float text_height =
      (logo.texture == ImTextureID{} ? ImGui::GetTextLineHeight()
                                     : logo_height) +
      ImGui::GetStyle().ItemSpacing.y + ImGui::GetTextLineHeight();

  const float top = ImGui::GetCursorPosY();
  if (icon.texture != ImTextureID{}) {
    ImGui::Image(icon.texture, ImVec2(icon_size, icon_size));
    // Around the icon's own rounded corners, which take in about a fifth of
    // its width.
    const float line = ui::scale::px(1.0f);
    ImGui::GetWindowDrawList()->AddRect(
        ImVec2(ImGui::GetItemRectMin().x - line * 0.5f,
               ImGui::GetItemRectMin().y - line * 0.5f),
        ImVec2(ImGui::GetItemRectMax().x + line * 0.5f,
               ImGui::GetItemRectMax().y + line * 0.5f),
        styles::color_u32(styles::MegatoyCol::AboutIconBorder),
        icon_size * 0.21f + line * 0.5f, ImDrawFlags_None, line);
    ImGui::SameLine(0.0f, ui::scale::px(12.0f));
    ImGui::SetCursorPosY(top +
                         std::max(0.0f, (icon_size - text_height) * 0.5f));
  }
  ImGui::BeginGroup();
  if (logo.texture != ImTextureID{}) {
    ImGui::Image(logo.texture, ImVec2(logo_width, logo_height));
  } else {
    ImGui::TextUnformatted("megatoy");
  }
  ImGui::TextColored(muted, "A YM2612 patch editor for Mega Drive / Genesis.");
  ImGui::EndGroup();
  if (icon.texture != ImTextureID{}) {
    ImGui::SetCursorPosY(
        std::max(ImGui::GetCursorPosY(),
                 top + icon_size + ImGui::GetStyle().ItemSpacing.y));
  }
  ImGui::Spacing();

  const float label_width =
      ImGui::CalcTextSize("Version").x + ImGui::GetStyle().ItemSpacing.x * 2.0f;
  ImGui::TextColored(muted, "Version");
  ImGui::SameLine(label_width);
  ImGui::TextUnformatted(megatoy::kVersionTag);
  ImGui::SameLine();
  if (ImGui::TextLink("Change Log")) {
    state.reset();
    ImGui::CloseCurrentPopup();
    open_change_log = true;
  }
  ImGui::TextColored(muted, "License");
  ImGui::SameLine(label_width);
  ImGui::TextUnformatted("MIT");
}

/// The components on the left, the chosen one's license text on the right.
/// Where the two do not fit side by side, the list alone, and a component
/// chosen from it shows its text in the list's place with a way back.
void render_licenses(AboutModalState &state) {
  ImGui::SeparatorText("Third-Party Licenses");
  const ImGuiStyle &style = ImGui::GetStyle();
  const ImVec4 muted = styles::color(styles::MegatoyCol::TextMuted);

  float name_width = 0.0f;
  float license_width = 0.0f;
  for (const License &license : kLicenses) {
    name_width = std::max(name_width, ImGui::CalcTextSize(license.name).x);
    license_width =
        std::max(license_width, ImGui::CalcTextSize(license.license).x);
  }
  const float list_width = name_width + license_width +
                           style.ItemSpacing.x * 2.0f +
                           style.WindowPadding.x * 2.0f;
  const float height = ui::scale::px(240.0f);
  const bool side_by_side =
      ImGui::GetContentRegionAvail().x >=
      list_width + style.ItemSpacing.x + ui::scale::px(kMinLicenseTextWidth);
  if (side_by_side) {
    state.license_open = false;
  }
  ImGui::PushStyleColor(ImGuiCol_ChildBg,
                        styles::color(styles::MegatoyCol::DialogPaneBg));
  ImGui::PushStyleColor(ImGuiCol_Border,
                        styles::color(styles::MegatoyCol::DialogPaneBorder));

  const auto render_text = [&](float text_height) {
    if (ImGui::BeginChild("##license_text", ImVec2(0.0f, text_height),
                          ImGuiChildFlags_Borders)) {
      if (ImGui::IsWindowAppearing()) {
        ImGui::SetScrollY(0.0f);
      }
      ImGui::PushTextWrapPos(0.0f);
      ImGui::TextUnformatted(license_text(state.selected_license).c_str());
      ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
  };

  if (state.license_open) {
    // Back to the list, at the top left, beside the component's name.
    if (ImGui::Button(ICON_MEGATOY_ARROW_LEFT "##back_to_licenses")) {
      state.license_open = false;
    }
    ImGui::SetItemTooltip("All licenses");
    ImGui::SameLine();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(kLicenses[state.selected_license].name);
    render_text(height - ImGui::GetFrameHeightWithSpacing());
    ImGui::PopStyleColor(2);
    return;
  }

  if (ImGui::BeginChild("##license_list",
                        ImVec2(side_by_side ? list_width : 0.0f, height),
                        ImGuiChildFlags_Borders)) {
    // Rows as tall as the patch tree's.
    ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
    const float right = ImGui::GetContentRegionAvail().x;
    for (int i = 0; i < static_cast<int>(std::size(kLicenses)); ++i) {
      const License &license = kLicenses[i];
      ImGui::PushID(i);
      if (ImGui::Selectable(license.name,
                            side_by_side && state.selected_license == i)) {
        state.selected_license = i;
        state.license_open = !side_by_side;
      }
      ImGui::SameLine(right - ImGui::CalcTextSize(license.license).x);
      ImGui::TextColored(muted, "%s", license.license);
      ImGui::PopID();
    }
    ImGui::PopStyleVar();
  }
  ImGui::EndChild();

  if (side_by_side) {
    ImGui::SameLine();
    render_text(height);
  }
  ImGui::PopStyleColor(2);
}

} // namespace

void render_about_dialog(AppState &app) {
  if (std::exchange(app.open_about, false)) {
    ImGui::OpenPopup("About megatoy");
  }
  static AboutModalState state;
  if (state.check.valid() && state.check.wait_for(std::chrono::seconds(0)) ==
                                 std::future_status::ready) {
    state.found = state.check.get();
  }
  // Nothing here is a decision, so anything that means "I am done looking"
  // closes it.
  auto scope =
      begin_modal("About megatoy", ModalDismiss::EscapeOrOutsideClick, 720.0f,
                  kDialogAutoHeight, styles::MegatoyCol::AboutBg);
  if (!scope.visible) {
    if (!ImGui::IsPopupOpen("About megatoy")) {
      state.reset();
    }
    return;
  }
  if (scope.dismissed || ImGui::IsWindowAppearing()) {
    state.reset();
  }

  render_header(state, app.open_change_log);
  ImGui::Spacing();
  render_licenses(state);

  ImGui::Spacing();
  ImGui::PushStyleColor(ImGuiCol_Text,
                        styles::color(styles::MegatoyCol::TextMuted));
  dialog_text("SEGA, Mega Drive, and Genesis are either registered trademarks "
              "or trademarks of SEGA Corporation. megatoy is an unofficial fan "
              "project and is not affiliated with or endorsed by SEGA.");
  ImGui::PopStyleColor();

  ImGui::Separator();
#if defined(__EMSCRIPTEN__)
  if (ImGui::Button("Open Releases Page")) {
    platform::open_url(std::string("https://github.com/") +
                       megatoy::kGithubUser + "/" + megatoy::kGithubRepo +
                       "/releases");
  }
#else
  render_update_check(state);
#endif
  ImGui::SameLine();
  align_buttons_right({dialog_button_width()});
  if (ImGui::Button("Close", ImVec2(dialog_button_width(), 0.0f))) {
    ImGui::CloseCurrentPopup();
  }

  end_modal();
}

} // namespace ui
