#include "gui/areas.hpp"
#include "gui/window_title.hpp"
#include "support/test.hpp"

namespace {

TEST_CASE("every view has its area") {
  using ui::areas::Area;
  using ui::areas::area_of;
  CHECK(area_of(ui::LIBRARY_ID) == Area::Sidebar);
  CHECK(area_of(ui::PREFERENCES_TITLE) == Area::Main);
  CHECK(area_of(ui::patch_editor_window_title("bass", 1)) == Area::Main);
  CHECK(area_of(ui::patch_editor_window_title("bass", 3)) == Area::Main);
  CHECK(area_of(ui::WAVEFORM_TITLE) == Area::FooterLeft);
  CHECK(area_of(ui::SOFT_KEYBOARD_TITLE) == Area::FooterRight);
  CHECK(area_of(ui::PATCH_LAB_TITLE) == Area::FooterRight);
  CHECK(area_of(ui::panel_window_title(
            ui::WAVEFORM_ICON, ui::WAVEFORM_TITLE)) == Area::FooterLeft);
  // Saved settings keep only the id after "###".
  CHECK(area_of("Patch Editor 2") == Area::Main);
  CHECK(!area_of("Patch Editor Help").has_value());
  CHECK(!area_of("Debug##Default").has_value());
}

} // namespace

