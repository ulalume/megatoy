#include "support/imgui_items.hpp"

#include <utility>

std::vector<ImGuiItem> &imgui_items() {
  static std::vector<ImGuiItem> items;
  return items;
}

// What ImGui calls when built with IMGUI_ENABLE_TEST_ENGINE.

void ImGuiTestEngineHook_ItemAdd(ImGuiContext *context, ImGuiID id,
                                 const ImRect &rect,
                                 const ImGuiLastItemData *) {
  const ImGuiWindow *window = context->CurrentWindow;
  const auto &scopes = window->IDStack;
  ImGuiItem item{id, window->Name, rect};
  item.rect.ClipWithFull(window->ClipRect);
  item.scope = scopes.Size > 0 ? scopes.back() : 0;
  item.outer_scope = scopes.Size > 1 ? scopes[scopes.Size - 2] : 0;
  imgui_items().push_back(std::move(item));
}

void ImGuiTestEngineHook_ItemInfo(ImGuiContext *, ImGuiID, const char *,
                                  ImGuiItemStatusFlags) {}

void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...) {}

const char *ImGuiTestEngine_FindItemDebugLabel(ImGuiContext *, ImGuiID) {
  return nullptr;
}
