#include "platform/system_text.hpp"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>
#include <cmath>
#include <memory>
#include <type_traits>

namespace platform {
namespace {

struct Release {
  void operator()(CFTypeRef object) const { CFRelease(object); }
};
template <typename Ref>
using Owned = std::unique_ptr<std::remove_pointer_t<Ref>, Release>;

} // namespace

SystemGlyph draw_system_glyph(char16_t character, float em) {
  const UniChar unit = character;
  const Owned<CTFontRef> interface_font(
      CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, em, nullptr));
  const Owned<CFStringRef> text(
      CFStringCreateWithCharacters(nullptr, &unit, 1));
  const Owned<CTFontRef> font(CTFontCreateForString(
      interface_font.get(), text.get(), CFRangeMake(0, 1)));
  // The font that stands in where there is none has a box for every character.
  const Owned<CFStringRef> name(CTFontCopyPostScriptName(font.get()));
  CGGlyph index = 0;
  if (CFEqual(name.get(), CFSTR("LastResort")) ||
      !CTFontGetGlyphsForCharacters(font.get(), &unit, &index, 1)) {
    return {};
  }

  // A pixel more on each side for the smoothed edges.
  const CGRect box = CGRectInset(
      CGRectIntegral(CTFontGetBoundingRectsForGlyphs(
          font.get(), kCTFontOrientationHorizontal, &index, nullptr, 1)),
      -1, -1);
  SystemGlyph glyph;
  glyph.left = static_cast<int>(CGRectGetMinX(box));
  glyph.top = static_cast<int>(-CGRectGetMaxY(box));
  glyph.width = static_cast<int>(CGRectGetWidth(box));
  glyph.height = static_cast<int>(CGRectGetHeight(box));
  glyph.advance = static_cast<float>(CTFontGetAdvancesForGlyphs(
      font.get(), kCTFontOrientationHorizontal, &index, nullptr, 1));
  glyph.alpha.resize(glyph.width * glyph.height);

  const Owned<CGColorSpaceRef> gray(CGColorSpaceCreateDeviceGray());
  const Owned<CGContextRef> context(
      CGBitmapContextCreate(glyph.alpha.data(), glyph.width, glyph.height, 8,
                            glyph.width, gray.get(), kCGImageAlphaNone));
  CGContextSetGrayFillColor(context.get(), 1, 1);
  // It would thicken the strokes.
  CGContextSetShouldSmoothFonts(context.get(), false);
  const CGPoint pen = CGPointMake(-CGRectGetMinX(box), -CGRectGetMinY(box));
  CTFontDrawGlyphs(font.get(), &index, &pen, 1, context.get());
  return glyph;
}

std::string composed(std::string_view text) {
  const Owned<CFStringRef> given(CFStringCreateWithBytes(
      nullptr, reinterpret_cast<const UInt8 *>(text.data()), text.size(),
      kCFStringEncodingUTF8, false));
  if (!given) {
    return std::string(text);
  }
  const Owned<CFMutableStringRef> joined(
      CFStringCreateMutableCopy(nullptr, 0, given.get()));
  CFStringNormalize(joined.get(), kCFStringNormalizationFormC);
  const CFRange all = CFRangeMake(0, CFStringGetLength(joined.get()));
  CFIndex size = 0;
  CFStringGetBytes(joined.get(), all, kCFStringEncodingUTF8, 0, false, nullptr,
                   0, &size);
  std::string result(size, '\0');
  CFStringGetBytes(joined.get(), all, kCFStringEncodingUTF8, 0, false,
                   reinterpret_cast<UInt8 *>(result.data()), size, nullptr);
  return result;
}

} // namespace platform
