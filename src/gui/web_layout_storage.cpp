#include "platform/platform_config.hpp"

#if defined(MEGATOY_PLATFORM_WEB)

#include "gui/web_layout_storage.hpp"

#include "platform/web/local_storage.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <string>
#include <string_view>

namespace ui {

namespace {

/// Raised whenever the default arrangement gains or loses a panel: one saved
/// before has no place for it, and gives way to the default.
constexpr const char *kLayoutKey = "megatoy_imgui_ini_v3";
constexpr const char *kPreviousLayoutKeys[] = {"megatoy_imgui_ini",
                                               "megatoy_imgui_ini_v2"};

std::string last_saved;

} // namespace

bool load_web_layout() {
  for (const char *previous : kPreviousLayoutKeys) {
    platform::web::remove_local_storage(previous);
  }
  last_saved = platform::web::read_local_storage(kLayoutKey).value_or("");
  if (last_saved.empty()) {
    return false;
  }
  ImGui::LoadIniSettingsFromMemory(last_saved.c_str(), last_saved.size());
  return true;
}

void save_web_layout() {
  ImGuiIO &io = ImGui::GetIO();
  if (!io.WantSaveIniSettings) {
    return;
  }
  io.WantSaveIniSettings = false;
  std::size_t size = 0;
  const char *data = ImGui::SaveIniSettingsToMemory(&size);
  const std::string current(data, size);
  if (current.empty() || current == last_saved) {
    return;
  }
  if (platform::web::write_local_storage(kLayoutKey, current)) {
    last_saved = current;
  } else {
    // Tried again after the next interval.
    ImGui::MarkIniSettingsDirty();
  }
}

} // namespace ui

#endif
