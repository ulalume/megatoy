#include "gui/layouts.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/window_title.hpp"
#include "support/drawn_app.hpp"

#include <string>
#include <string_view>

namespace {

struct Screen : DrawnApp {
  Screen() : DrawnApp(ImVec2(1200, 800)) { frames(5); }

  PreferenceManager::UIPreferences &prefs = app.state.prefs;

  const ImGuiWindow &view(const char *id) const {
    const ImGuiWindow *window = ImGui::FindWindowByName(id);
    CHECK(window != nullptr);
    return *window;
  }
  float library() const { return view(ui::LIBRARY_ID).Size.x; }
  float waveform() const { return view(ui::WAVEFORM_TITLE).Size.x; }

  /// Points at the divider at the right of `id`; returns how far down.
  float point_at_divider(const char *id) {
    const ImGuiWindow &left = view(id);
    const float y = left.Pos.y + left.Size.y * 0.5f;
    point_at(ImVec2(left.Pos.x + left.Size.x + 1.0f, y));
    frame();
    return y;
  }
  /// Moves that divider to `x` as the pointer holds it, to be let go by
  /// hold(false).
  void hold_divider(const char *id, float x) {
    const float y = point_at_divider(id);
    hold(true);
    point_at(ImVec2(x + 1.0f, y));
  }
  void drag_divider(const char *id, float x) {
    hold_divider(id, x);
    hold(false);
    frames(2);
  }

  void resize(float width, float height = 800.0f) {
    ImGui::GetIO().DisplaySize = ImVec2(width, height);
    frames(4);
  }

  void click_at(ImVec2 at) {
    point_at(at);
    hold(true);
    hold(false);
    frames(2);
  }
  void click(std::string_view name, std::string_view window, int nth = 0) {
    const auto item = find_item(name, window, nth);
    CHECK(item.has_value());
    click_at(item->GetCenter());
  }

  /// How many popups are open, one over the other.
  int popups() const { return GImGui->OpenPopupStack.Size; }
};

TEST_CASE("the library and the waveform are equally wide") {
  Screen screen;
  auto &prefs = screen.prefs;
  const float least = ui::layouts::library_min_width();
  const auto check_widths = [&](float width) {
    CHECK(screen.library() == width);
    CHECK(screen.waveform() == width);
  };
  CHECK(screen.library() == screen.waveform());

  // Whichever's divider is held, the other's goes along in the same frame.
  screen.hold_divider(ui::LIBRARY_ID, 400.0f);
  check_widths(400.0f);
  screen.hold(false);
  screen.hold_divider(ui::WAVEFORM_TITLE, 350.0f);
  check_widths(350.0f);
  screen.hold(false);
  screen.frames(2);
  check_widths(350.0f);

  // Let go, they leave the least widths to either side.
  screen.drag_divider(ui::WAVEFORM_TITLE, 150.0f);
  check_widths(least);
  screen.drag_divider(ui::LIBRARY_ID, 1100.0f);
  check_widths(900.0f);

  // Dragged while the other is hidden.
  prefs.show_patch_selector = false;
  screen.frames(3);
  screen.drag_divider(ui::WAVEFORM_TITLE, 420.0f);
  prefs.show_patch_selector = true;
  screen.frames(1);
  check_widths(420.0f);
  prefs.show_waveform = false;
  screen.frames(3);
  screen.drag_divider(ui::LIBRARY_ID, 380.0f);
  prefs.show_waveform = true;
  screen.frames(1);
  check_widths(380.0f);

  // Dragged shut by either's divider they both close, and come back as wide as
  // they were.
  for (const char *id : {ui::LIBRARY_ID, ui::WAVEFORM_TITLE}) {
    screen.drag_divider(id, 50.0f);
    CHECK(!prefs.show_patch_selector);
    CHECK(!prefs.show_waveform);
    prefs.show_patch_selector = prefs.show_waveform = true;
    screen.frames(3);
    check_widths(380.0f);
  }

  // They narrow before the rest as the window does, and come back with it.
  screen.resize(1000.0f);
  check_widths(least);
  // Pressed and not moved, the divider changes nothing about that.
  screen.drag_divider(ui::LIBRARY_ID, least);
  screen.resize(450.0f);
  CHECK(screen.waveform() == 450.0f);
  screen.resize(1200.0f);
  check_widths(380.0f);
}

TEST_CASE("the library and the waveform stop together at the next editor") {
  Screen screen;
  auto &session = screen.app.services.patch_session;
  session.open_new_document();
  const auto second = session.open_new_document();
  screen.frames(2);
  ImGui::DockBuilderSplitNode(
      ImGui::DockBuilderGetCentralNode(ImGui::GetMainViewport()->ID)->ID,
      ImGuiDir_Right, 0.4f, &screen.window.view.document_ui(second).dock_target,
      nullptr);
  screen.frames(3);

  const float width = screen.library();
  for (const char *id : {ui::LIBRARY_ID, ui::WAVEFORM_TITLE}) {
    screen.hold_divider(id, 1000.0f);
    CHECK(screen.library() > width);
    CHECK(screen.waveform() == screen.library());
    screen.hold(false);
    screen.drag_divider(id, width);
  }
}

TEST_CASE("the library's and the waveform's divider lights up as one") {
  Screen screen;
  // From where to where the line is lit, in one piece.
  const auto lit = [&](ImGuiCol color) {
    const ImU32 wanted = ImGui::GetColorU32(color);
    float top = 0.0f;
    float bottom = 0.0f;
    for (const ImGuiWindow *window : GImGui->Windows) {
      const auto &vertices = window->DrawList->VtxBuffer;
      for (int i = 0; window->Active && i + 3 < vertices.Size; i += 4) {
        if (vertices[i].col == wanted &&
            vertices[i + 2].pos.y - vertices[i].pos.y > bottom - top) {
          top = vertices[i].pos.y;
          bottom = vertices[i + 2].pos.y;
        }
      }
    }
    return ImVec2(top, bottom);
  };
  const auto check_whole = [&](ImGuiCol color) {
    const ImGuiWindow &waveform = screen.view(ui::WAVEFORM_TITLE);
    CHECK(lit(color).x == screen.view(ui::LIBRARY_ID).Pos.y);
    CHECK(lit(color).y == waveform.Pos.y + waveform.Size.y);
  };
  for (const char *id : {ui::LIBRARY_ID, ui::WAVEFORM_TITLE}) {
    screen.point_at_divider(id);
    screen.frames(5);
    check_whole(ImGuiCol_SeparatorHovered);
    screen.hold(true);
    check_whole(ImGuiCol_SeparatorActive);
    screen.hold(false);
  }

  // Alone when the other is hidden.
  screen.prefs.show_patch_selector = false;
  screen.frames(3);
  screen.point_at_divider(ui::WAVEFORM_TITLE);
  screen.frames(5);
  CHECK(lit(ImGuiCol_SeparatorHovered).x ==
        screen.view(ui::WAVEFORM_TITLE).Pos.y);
}

TEST_CASE("where the dividers cross both are moved") {
  Screen screen;
  const auto bottom = [&] {
    const ImGuiWindow &library = screen.view(ui::LIBRARY_ID);
    return library.Pos.y + library.Size.y;
  };
  const auto drag = [&](ImVec2 by) {
    const ImVec2 from(screen.library() + 3.0f, bottom() + 3.0f);
    screen.point_at(from);
    screen.frames(5);
    CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeAll);
    screen.hold(true);
    screen.point_at(ImVec2(from.x + by.x, from.y + by.y));
    screen.frame();
  };

  const float width = screen.library();
  const float height = bottom();
  drag(ImVec2(60.0f, -90.0f));
  CHECK(screen.library() == width + 60.0f);
  CHECK(screen.waveform() == width + 60.0f);
  CHECK(bottom() == height - 90.0f);
  screen.hold(false);
  screen.frames(2);
  CHECK(screen.library() == width + 60.0f);
  CHECK(screen.waveform() == width + 60.0f);
  CHECK(bottom() == height - 90.0f);

  // Elsewhere along it, the one between the rows moves alone.
  screen.point_at(ImVec2(800.0f, bottom() + 3.0f));
  screen.frames(5);
  CHECK(ImGui::GetMouseCursor() == ImGuiMouseCursor_ResizeNS);
  screen.hold(true);
  screen.point_at(ImVec2(screen.library() + 3.0f, bottom() + 43.0f));
  screen.hold(false);
  screen.frames(2);
  CHECK(screen.library() == width + 60.0f);
  CHECK(bottom() == height - 50.0f);

  // Beside the library alone, and dragged shut.
  screen.prefs.show_waveform = false;
  screen.frames(3);
  drag(ImVec2(-20.0f, 10.0f));
  CHECK(screen.library() == width + 40.0f);
  CHECK(bottom() == height - 40.0f);
  screen.hold(false);
  screen.frames(2);
  drag(ImVec2(-width, 0.0f));
  screen.hold(false);
  screen.frames(2);
  CHECK(!screen.prefs.show_patch_selector);
}

TEST_CASE("the Library's button stays as it is while the Library closes") {
  Screen screen;
  // The room what is drawn in `color` takes in the item called `name`.
  const auto drawn = [&](ImU32 color, const char *name) {
    auto item = screen.find_item(name);
    CHECK(item.has_value());
    item->Expand(1.0f);
    ImRect room(FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX);
    for (const ImGuiWindow *window : GImGui->Windows) {
      for (const ImDrawVert &vert : window->DrawList->VtxBuffer) {
        if (window->Active && vert.col == color && item->Contains(vert.pos)) {
          room.Add(vert.pos);
        }
      }
    }
    return room;
  };
  const auto check_same = [](const ImRect &a, const ImRect &b) {
    CHECK(a.Min.x == b.Min.x);
    CHECK(a.Min.y == b.Min.y);
    CHECK(a.Max.x == b.Max.x);
    CHECK(a.Max.y == b.Max.y);
  };

  const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text);
  const ImU32 faint = ui::styles::color_u32(ui::styles::MegatoyCol::TextMuted);
  const ImRect fill =
      drawn(ImGui::GetColorU32(ImGuiCol_TabSelected), "##sidebar");
  const ImRect icon = drawn(text, "##sidebar");
  CHECK(icon.GetWidth() > 0.0f);

  screen.click("##sidebar", ui::LIBRARY_ID);
  CHECK(!screen.prefs.show_patch_selector);
  screen.point_at(screen.find_item("##folded_library")->GetCenter());
  screen.frame();
  const ImRect closed =
      drawn(ImGui::GetColorU32(ImGuiCol_TabHovered), "##folded_library");
  check_same(closed, fill);
  check_same(drawn(faint, "##folded_library"), icon);
}

TEST_CASE("the keyboard and the waveform on it keep their heights") {
  Screen screen;
  const float keyboard = screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y;
  screen.resize(390.0f);
  const float waveform = screen.view(ui::WAVEFORM_TITLE).Size.y;
  for (const float height : {800.0f, 350.0f}) {
    CHECK(screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y == keyboard);
    CHECK(screen.view(ui::WAVEFORM_TITLE).Size.y == waveform);
    screen.resize(840.0f, height);
    CHECK(screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y == keyboard);
    screen.resize(390.0f);
  }
  CHECK(screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y == keyboard);
  CHECK(screen.view(ui::WAVEFORM_TITLE).Size.y == waveform);
}

TEST_CASE("the footer comes back from a window too low for it") {
  Screen screen;
  auto &prefs = screen.prefs;
  const float low = 30.0f;
  const float high = 1300.0f;
  const auto keyboard = [&] {
    return screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y;
  };
  const auto waveform = [&] { return screen.view(ui::WAVEFORM_TITLE).Size.y; };
  const float height = keyboard();
  screen.resize(390.0f, high);
  const float above = waveform();
  CHECK(keyboard() == height);

  // Widened while low, and narrowed.
  screen.resize(390.0f, low);
  screen.resize(1300.0f, low);
  screen.resize(1300.0f, high);
  CHECK(keyboard() == height);
  CHECK(waveform() == height);
  screen.resize(1300.0f, low);
  screen.resize(390.0f, low);
  screen.resize(390.0f, high);
  CHECK(keyboard() == height);
  CHECK(waveform() == above);

  // The waveform closed while low, and shown again.
  screen.resize(390.0f, low);
  prefs.show_waveform = false;
  screen.frames(3);
  screen.resize(390.0f, high);
  CHECK(keyboard() == height);
  screen.resize(390.0f, low);
  prefs.show_waveform = true;
  screen.frames(3);
  screen.resize(390.0f, high);
  CHECK(keyboard() == height);
  CHECK(waveform() == above);
}

TEST_CASE("a footer laid out with no height gets one") {
  Screen screen;
  auto &prefs = screen.prefs;
  const float least = 60.0f;
  const auto flatten = [&] {
    ImGuiDockNode *footer =
        screen.view(ui::WAVEFORM_TITLE).DockNode->ParentNode;
    for (ImGuiDockNode *node :
         {footer, footer->ChildNodes[0], footer->ChildNodes[1]}) {
      node->SizeRef.y = 0.0f;
    }
    screen.frames(3);
  };
  const auto check_shown = [&] {
    CHECK(screen.view(ui::SOFT_KEYBOARD_TITLE).Size.y >= least);
    CHECK(screen.view(ui::WAVEFORM_TITLE).Size.y >= least);
  };

  for (const float width : {1300.0f, 390.0f}) {
    screen.resize(width, 1300.0f);
    flatten();
    check_shown();
  }
  screen.resize(1300.0f, 1300.0f);
  check_shown();

  // The default arrangement, built in a window with no room for the footer.
  screen.resize(1300.0f, 30.0f);
  screen.reset_layout();
  screen.frames(3);
  screen.resize(1300.0f, 1300.0f);
  check_shown();
}

TEST_CASE("Settings closes as a dialog and stays under what it asks") {
  Screen screen;
  auto &state = screen.app.state;
  const ImVec2 outside(20.0f, 400.0f);
  const auto open = [&] {
    screen.click("##settings_button", "##footer_bar");
    CHECK(screen.popups() == 1);
  };

  open();
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 0);
  open();
  screen.click_at(outside);
  CHECK(screen.popups() == 0);
  open();
  screen.click("Close", ui::SETTINGS_TITLE);
  CHECK(screen.popups() == 0);

  // A list in it takes Escape and a click outside first.
  open();
  for (const bool escape : {true, false}) {
    screen.click("Theme", ui::SETTINGS_TITLE);
    CHECK(screen.popups() == 2);
    if (escape) {
      screen.press(ImGuiKey_Escape);
    } else {
      screen.click_at(outside);
    }
    CHECK(screen.popups() == 1);
  }

  // Once something is chosen in the list, they are Settings' again.
  screen.click("Theme", ui::SETTINGS_TITLE);
  screen.click("ImGui Dark", "##Combo");
  CHECK(screen.popups() == 1);
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 0);
  open();

  // So does a custom key that waits for a press, while its page shows.
  screen.prefs.midi_keyboard_custom_keys = true;
  screen.click("##page", ui::SETTINGS_TITLE, 5);
  screen.click("##piano", ui::SETTINGS_TITLE);
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 1);
  screen.click("##piano", ui::SETTINGS_TITLE);
  screen.click("##page", ui::SETTINGS_TITLE, 0);
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 0);
  open();

  const auto ask = [&] {
    state.danger_confirmation = {"Remove Folder?", "Remove it?", "Remove",
                                 [] {}};
    screen.frames(3);
  };
  ask();
  CHECK(screen.popups() == 2);
  screen.press(ImGuiKey_Escape);
  CHECK(!state.danger_confirmation);
  CHECK(screen.popups() == 1);
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 0);

  // Closed in the frame something is asked, it leaves the question open.
  open();
  state.danger_confirmation = {"Remove Folder?", "Remove it?", "Remove", [] {}};
  screen.press(ImGuiKey_Escape);
  CHECK(screen.popups() == 1);
  CHECK(state.danger_confirmation.has_value());
  screen.press(ImGuiKey_Escape);
  CHECK(!state.danger_confirmation);

  // It does not open over another dialog.
  ask();
  state.open_settings = true;
  screen.frames(3);
  CHECK(screen.popups() == 1);
  screen.press(ImGuiKey_Escape);
  CHECK(!state.danger_confirmation);
  CHECK(screen.popups() == 0);
}

} // namespace
