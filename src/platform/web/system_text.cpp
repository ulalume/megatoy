#include "platform/system_text.hpp"

#include "platform/web/js_string.hpp"

#include <emscripten.h>

EM_JS_DEPS(megatoy_system_text, "$stringToNewUTF8");

// clang-format off
// Measures a character for megatoy_draw_glyph() to draw next. `box` gets its
// left, top, width and height.
EM_JS(float, megatoy_measure_glyph, (int character, float em, int *box), {
  if (!Module.__megatoyGlyph) {
    const canvas = document.createElement("canvas");
    canvas.lang = navigator.language;
    Module.__megatoyGlyph = {
      canvas, context: canvas.getContext("2d", {willReadFrequently: true})
    };
  }
  const glyph = Module.__megatoyGlyph;
  glyph.text = String.fromCharCode(character);
  glyph.font = em + "px system-ui, sans-serif";
  glyph.context.font = glyph.font;
  const size = glyph.context.measureText(glyph.text);
  // A pixel more on each side for the smoothed edges.
  glyph.left = Math.floor(-size.actualBoundingBoxLeft) - 1;
  glyph.top = Math.floor(-size.actualBoundingBoxAscent) - 1;
  glyph.canvas.width = Math.ceil(size.actualBoundingBoxRight) + 1 - glyph.left;
  glyph.canvas.height =
      Math.ceil(size.actualBoundingBoxDescent) + 1 - glyph.top;
  HEAP32.set([glyph.left, glyph.top, glyph.canvas.width, glyph.canvas.height],
             box >> 2);
  return size.width;
});

EM_JS(void, megatoy_draw_glyph, (unsigned char *alpha), {
  const {canvas, context, text, font, left, top} = Module.__megatoyGlyph;
  context.font = font;
  context.fillText(text, -left, -top);
  const pixels = context.getImageData(0, 0, canvas.width, canvas.height).data;
  for (let i = 0; i < canvas.width * canvas.height; ++i) {
    HEAPU8[alpha + i] = pixels[i * 4 + 3];
  }
});

// UTF-8 is composed. Null for what is not in the encoding.
EM_JS(char *, megatoy_decode, (const char *text, int size, bool shift_jis), {
  try {
    const encoding = shift_jis ? "shift_jis" : "utf-8";
    const given = new TextDecoder(encoding, {fatal: true, ignoreBOM: true})
        .decode(HEAPU8.slice(text, text + size));
    return stringToNewUTF8(shift_jis ? given : given.normalize());
  } catch (error) {
    return 0;
  }
});
// clang-format on

namespace platform {

SystemGlyph draw_system_glyph(char16_t character, float em) {
  int box[4];
  const float advance = megatoy_measure_glyph(character, em, box);
  SystemGlyph glyph{box[0], box[1], box[2], box[3], advance, {}};
  glyph.alpha.resize(glyph.width * glyph.height);
  megatoy_draw_glyph(glyph.alpha.data());
  return glyph;
}

std::string composed_by_system(std::string_view text) {
  return web::take_js_string(megatoy_decode(text.data(), text.size(), false))
      .value_or(std::string(text));
}

std::optional<std::string> from_shift_jis(std::string_view bytes) {
  return web::take_js_string(megatoy_decode(bytes.data(), bytes.size(), true));
}

} // namespace platform
