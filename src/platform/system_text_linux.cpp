#include "platform/system_text.hpp"

#include <memory>
#include <pango/pangocairo.h>

namespace platform {
namespace {

template <typename Object, void (*free)(Object *)> struct Free {
  void operator()(Object *object) const { free(object); }
};
template <typename Object, void (*free)(Object *)>
using Owned = std::unique_ptr<Object, Free<Object, free>>;

template <typename Object> void unref(Object *object) {
  g_object_unref(object);
}

} // namespace

SystemGlyph draw_system_glyph(char16_t character, float em) {
  static const Owned<PangoContext, unref> context = [] {
    PangoContext *made =
        pango_font_map_create_context(pango_cairo_font_map_get_default());
    // The process may not have taken its locale from the environment.
    pango_context_set_language(
        made, pango_language_from_string(g_get_language_names()[0]));
    return Owned<PangoContext, unref>(made);
  }();
  const Owned<PangoFontDescription, pango_font_description_free> font(
      pango_font_description_from_string("sans-serif"));
  pango_font_description_set_absolute_size(font.get(), em * PANGO_SCALE);
  const Owned<PangoLayout, unref> layout(pango_layout_new(context.get()));
  pango_layout_set_font_description(layout.get(), font.get());
  char text[6];
  pango_layout_set_text(layout.get(), text, g_unichar_to_utf8(character, text));
  if (pango_layout_get_unknown_glyphs_count(layout.get()) > 0) {
    return {};
  }

  PangoLayoutLine *line = pango_layout_get_line_readonly(layout.get(), 0);
  PangoRectangle ink;
  PangoRectangle logical;
  pango_layout_line_get_pixel_extents(line, &ink, &logical);
  // A pixel more on each side for the smoothed edges.
  SystemGlyph glyph{ink.x - 1,
                    ink.y - 1,
                    ink.width + 2,
                    ink.height + 2,
                    static_cast<float>(logical.width),
                    {}};

  const Owned<cairo_surface_t, cairo_surface_destroy> surface(
      cairo_image_surface_create(CAIRO_FORMAT_A8, glyph.width, glyph.height));
  const Owned<cairo_t, cairo_destroy> drawing(cairo_create(surface.get()));
  cairo_move_to(drawing.get(), -glyph.left, -glyph.top);
  pango_cairo_show_layout_line(drawing.get(), line);
  cairo_surface_flush(surface.get());
  const auto *row = cairo_image_surface_get_data(surface.get());
  for (int y = 0; y < glyph.height; ++y) {
    glyph.alpha.insert(glyph.alpha.end(), row, row + glyph.width);
    row += cairo_image_surface_get_stride(surface.get());
  }
  return glyph;
}

std::string composed_by_system(std::string_view text) {
  const std::unique_ptr<gchar, decltype(&g_free)> result(
      g_utf8_normalize(text.data(), text.size(), G_NORMALIZE_NFC), g_free);
  return result ? std::string(result.get()) : std::string(text);
}

std::optional<std::string> from_shift_jis(std::string_view bytes) {
  const std::unique_ptr<gchar, decltype(&g_free)> result(
      g_convert(bytes.data(), bytes.size(), "UTF-8", "CP932", nullptr, nullptr,
                nullptr),
      g_free);
  return result ? std::optional<std::string>(result.get()) : std::nullopt;
}

} // namespace platform
