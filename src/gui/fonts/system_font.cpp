#include "gui/fonts/system_font.hpp"

#include "platform/system_text.hpp"

#include <imgui.h>
#include <imgui_internal.h>

namespace {

/// The character itself, or 0 for one that is left to ImGui's fallback:
/// a control character, one for private use, which is the icon font's, and
/// IM_UNICODE_CODEPOINT_INVALID, which stands for what is no text.
int glyph_index(ImFontAtlas *, ImFontConfig *, ImWchar character) {
  const bool private_use = character >= 0xE000 && character <= 0xF8FF;
  return character > 0xFF && !private_use &&
                 character != IM_UNICODE_CODEPOINT_INVALID
             ? character
             : 0;
}

bool load_glyph(ImFontAtlas *atlas, ImFontConfig *source, ImFontBaked *baked,
                void *, int character, ImFontGlyph *glyph, float *advance) {
  const float density = source->RasterizerDensity * baked->RasterizerDensity;
  const auto drawn = platform::draw_system_glyph(
      static_cast<char16_t>(character), baked->Size * density);
  if (drawn.alpha.empty()) {
    return false;
  }
  if (advance) {
    *advance = drawn.advance / density;
    return true;
  }

  const auto id = ImFontAtlasPackAddRect(atlas, drawn.width, drawn.height);
  if (id == ImFontAtlasRectId_Invalid) {
    return false;
  }
  const float baseline = IM_ROUND(baked->Ascent);
  glyph->AdvanceX = drawn.advance / density;
  glyph->X0 = drawn.left / density;
  glyph->Y0 = drawn.top / density + baseline;
  glyph->X1 = glyph->X0 + drawn.width / density;
  glyph->Y1 = glyph->Y0 + drawn.height / density;
  glyph->Visible = true;
  glyph->PackId = id;
  ImFontAtlasBakedSetFontGlyphBitmap(
      atlas, baked, source, glyph, ImFontAtlasPackGetRect(atlas, id),
      drawn.alpha.data(), ImTextureFormat_Alpha8, drawn.width);
  return true;
}

} // namespace

void ui::init_system_font() {
  static const ImFontLoader loader = [] {
    ImFontLoader system;
    system.Name = "system";
    system.FontSrcGetGlyphIndexFromCodepoint = glyph_index;
    system.FontBakedLoadGlyph = load_glyph;
    return system;
  }();
  ImFontConfig config;
  config.MergeMode = true;
  config.PixelSnapH = true;
  config.FontLoader = &loader;
  ImGui::GetIO().Fonts->AddFont(&config);
}
