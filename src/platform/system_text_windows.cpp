#include "platform/system_text.hpp"

#include "core/utf8_utils.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <dwrite_2.h>
#include <wrl/client.h>

namespace platform {
namespace {

using Microsoft::WRL::ComPtr;

/// Empty when `bytes` are not in the code page.
std::wstring decoded(std::string_view bytes, UINT code_page) {
  const int size = static_cast<int>(bytes.size());
  std::wstring text(size, L'\0');
  text.resize(MultiByteToWideChar(code_page, MB_ERR_INVALID_CHARS, bytes.data(),
                                  size, text.data(), size));
  return text;
}

/// One character in the user's language, on the stack: it is never freed.
class Character final : public IDWriteTextAnalysisSource {
public:
  explicit Character(WCHAR character) : character_(character) {
    GetUserDefaultLocaleName(language_, LOCALE_NAME_MAX_LENGTH);
  }

  IFACEMETHODIMP QueryInterface(REFIID, void **out) override {
    *out = nullptr;
    return E_NOINTERFACE;
  }
  IFACEMETHODIMP_(ULONG) AddRef() override { return 1; }
  IFACEMETHODIMP_(ULONG) Release() override { return 1; }

  IFACEMETHODIMP GetTextAtPosition(UINT32 position, const WCHAR **text,
                                   UINT32 *length) override {
    *text = position == 0 ? &character_ : nullptr;
    *length = position == 0 ? 1 : 0;
    return S_OK;
  }
  IFACEMETHODIMP GetTextBeforePosition(UINT32, const WCHAR **text,
                                       UINT32 *length) override {
    *text = nullptr;
    *length = 0;
    return S_OK;
  }
  IFACEMETHODIMP_(DWRITE_READING_DIRECTION)
  GetParagraphReadingDirection() override {
    return DWRITE_READING_DIRECTION_LEFT_TO_RIGHT;
  }
  IFACEMETHODIMP GetLocaleName(UINT32, UINT32 *length,
                               const WCHAR **language) override {
    *length = 1;
    *language = language_;
    return S_OK;
  }
  IFACEMETHODIMP
  GetNumberSubstitution(UINT32, UINT32 *length,
                        IDWriteNumberSubstitution **substitution) override {
    *length = 1;
    *substitution = nullptr;
    return S_OK;
  }

private:
  WCHAR character_;
  WCHAR language_[LOCALE_NAME_MAX_LENGTH] = L"";
};

struct DirectWrite {
  ComPtr<IDWriteFactory2> factory;
  ComPtr<IDWriteFontFallback> fallback;

  DirectWrite() {
    if (SUCCEEDED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory2),
            reinterpret_cast<IUnknown **>(factory.GetAddressOf())))) {
      factory->GetSystemFontFallback(&fallback);
    }
  }
};

} // namespace

SystemGlyph draw_system_glyph(char16_t character, float em) {
  static const DirectWrite system;
  Character text(static_cast<WCHAR>(character));
  UINT32 length = 0;
  FLOAT scale = 1.0f;
  ComPtr<IDWriteFont> font;
  ComPtr<IDWriteFontFace> face;
  if (!system.fallback ||
      FAILED(system.fallback->MapCharacters(
          &text, 0, 1, nullptr, L"Segoe UI", DWRITE_FONT_WEIGHT_NORMAL,
          DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, &length, &font,
          &scale)) ||
      !font || FAILED(font->CreateFontFace(&face))) {
    return {};
  }

  const UINT32 codepoint = character;
  UINT16 index = 0;
  DWRITE_FONT_METRICS units;
  DWRITE_GLYPH_METRICS size;
  face->GetGlyphIndices(&codepoint, 1, &index);
  face->GetMetrics(&units);
  face->GetDesignGlyphMetrics(&index, 1, &size);

  const DWRITE_GLYPH_RUN run{face.Get(), em * scale, 1,     &index,
                             nullptr,    nullptr,    FALSE, 0};
  ComPtr<IDWriteGlyphRunAnalysis> picture;
  RECT box;
  if (index == 0 ||
      FAILED(system.factory->CreateGlyphRunAnalysis(
          &run, nullptr, DWRITE_RENDERING_MODE_NATURAL_SYMMETRIC,
          DWRITE_MEASURING_MODE_NATURAL, DWRITE_GRID_FIT_MODE_DEFAULT,
          DWRITE_TEXT_ANTIALIAS_MODE_GRAYSCALE, 0.0f, 0.0f, &picture)) ||
      FAILED(
          picture->GetAlphaTextureBounds(DWRITE_TEXTURE_ALIASED_1x1, &box))) {
    return {};
  }
  // A pixel more on each side, so that a blank has a picture too.
  InflateRect(&box, 1, 1);
  SystemGlyph glyph{static_cast<int>(box.left),
                    static_cast<int>(box.top),
                    static_cast<int>(box.right - box.left),
                    static_cast<int>(box.bottom - box.top),
                    size.advanceWidth * em * scale / units.designUnitsPerEm,
                    {}};
  glyph.alpha.resize(glyph.width * glyph.height);
  picture->CreateAlphaTexture(DWRITE_TEXTURE_ALIASED_1x1, &box,
                              glyph.alpha.data(),
                              static_cast<UINT32>(glyph.alpha.size()));
  return glyph;
}

std::string composed_by_system(std::string_view text) {
  const std::wstring given = decoded(text, CP_UTF8);
  // NFC makes three units of one at most.
  std::wstring result(given.size() * 3, L'\0');
  const int length = NormalizeString(
      NormalizationC, given.data(), static_cast<int>(given.size()),
      result.data(), static_cast<int>(result.size()));
  if (given.empty() || length <= 0) {
    return std::string(text);
  }
  result.resize(length);
  return megatoy::utf8::from_path(result);
}

std::optional<std::string> from_shift_jis(std::string_view bytes) {
  const std::wstring text = decoded(bytes, 932);
  return text.empty() && !bytes.empty()
             ? std::nullopt
             : std::optional(megatoy::utf8::from_path(text));
}

} // namespace platform
