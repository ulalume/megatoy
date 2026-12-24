#include "gui/fonts/icon_font.hpp"
#include "gui/fonts/system_font.hpp"
#include "support/headless_imgui.hpp"

TEST_CASE("the system's fonts fill in what the app's font lacks") {
  const HeadlessImGui gui;
  ui::init_icon_font();
  ui::init_system_font();
  ImGui::NewFrame();

  auto *font = ImGui::GetFontBaked();
  const auto source = [font](ImWchar character) {
    const auto *glyph = font->FindGlyphNoFallback(character);
    return glyph == nullptr ? -1 : static_cast<int>(glyph->SourceIdx);
  };
  CHECK(source('A') == 0);
  CHECK(source(ICON_MIN_MEGATOY) == 1);
  CHECK(source(0x0416) == 2); // Cyrillic
  CHECK(source(IM_UNICODE_CODEPOINT_INVALID) == -1);
  ImGui::EndFrame();
}
