#include "gui/web_storage_dialogs.hpp"

#include "gui/components/modal.hpp"
#include "platform/web/web_storage.hpp"
#include <cfloat>
#include <imgui.h>
#include <string>

namespace ui {

void render_awaited_flush_ui() {
  constexpr const char *kId = "###AwaitedStorageFlush";
  const auto *flush = platform::web::awaited_flush();
  if (flush == nullptr) {
    close_modal(kId);
    return;
  }
  const auto title = flush->title + kId;
  // Opening one that is open resets it.
  if (!ImGui::IsPopupOpen(title.c_str())) {
    ImGui::OpenPopup(title.c_str());
  }
  // No Cancel: nothing stops a flush.
  if (begin_modal(title.c_str(), ModalDismiss::None).visible) {
    ImGui::TextUnformatted(flush->progress.c_str());
    ImGui::TextDisabled("Saving the change to browser storage.");
    ImGui::ProgressBar(static_cast<float>(-1.0 * ImGui::GetTime()),
                       ImVec2(-FLT_MIN, 0));
    end_modal();
  }
}

} // namespace ui
