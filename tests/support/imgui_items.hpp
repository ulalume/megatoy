#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <string>
#include <string_view>
#include <vector>

/// A widget or child window as ImGui took it in while the frame was built.
struct ImGuiItem {
  ImGuiID id = 0;
  /// The name of the window it is in, and what of it shows there.
  std::string window;
  ImRect rect;
  /// The top of the ID stack it was made on, and the ID under that.
  ImGuiID scope = 0;
  ImGuiID outer_scope = 0;

  /// Whether it, or what was pushed on the ID stack just for it, is `name`.
  bool is(std::string_view name) const {
    return ImHashStr(name.data(), name.size(), scope) == id ||
           ImHashStr(name.data(), name.size(), outer_scope) == scope;
  }
};

/// The items of the frames built since this was last cleared, in the order they
/// were made. Filled where megatoy_imgui_items is linked and the context's
/// TestEngineHookItems is set.
std::vector<ImGuiItem> &imgui_items();
