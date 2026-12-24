// Uses the app's windows by a script and writes what each of them draws at each
// step. Without a scene to play it lists them. See docs/TEST.md.

#define DOCTEST_CONFIG_IMPLEMENT
#include "app/document_actions.hpp"
#include "core/status.hpp"
#include "gui/components/star_rating.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/image/texture_utils.hpp"
#include "gui/layouts.hpp"
#include "gui/native_menu.hpp"
#include "gui/os_file_drop.hpp"
#include "gui/window_title.hpp"
#include "patches/background_folder_scan.hpp"
#include "support/drawn_app.hpp"
#include "support/fake_desktop.hpp"
#include "support/files.hpp"
#include "support/patches.hpp"
#include "update/update_checker.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <iostream>
#include <map>
#include <random>
#include <regex>
#include <thread>

// What the program defines, the linker does not take from a library.

namespace {
template <typename Point> Point drawn_time() {
  const double seconds = ImGui::GetCurrentContext() ? ImGui::GetTime() : 0.0;
  return Point(std::chrono::duration_cast<typename Point::duration>(
      std::chrono::duration<double>(1e9 + seconds)));
}
} // namespace

#if !defined(_MSC_VER)
std::chrono::steady_clock::time_point
std::chrono::steady_clock::now() noexcept {
  return drawn_time<time_point>();
}
std::chrono::system_clock::time_point
std::chrono::system_clock::now() noexcept {
  return drawn_time<time_point>();
}
#if defined(_LIBCPP_VERSION)
std::random_device::result_type std::random_device::operator()() {
#else
std::random_device::result_type std::random_device::_M_getval() {
#endif
  static result_type last = 1000000000;
  return ++last;
}
#endif

ImTextureID gfx::create_texture_from_rgba(const void *, int, int, bool) {
  static ImTextureID last = 0;
  return ++last;
}

/// The menus are the ones ImGui draws on every system.
bool ui::native_menu::available() { return false; }
void ui::native_menu::install(Hooks) {}
void ui::native_menu::release_close_window_shortcut() {}

namespace {
/// A check for updates ends once this has its answer.
std::atomic<const update::UpdateCheckResult *> update_answer{nullptr};
/// What the scan of a folder has come to.
patches::background_folder_scan::Status folder_scan;
} // namespace

update::UpdateCheckResult update::check_for_updates(std::string_view,
                                                    const std::atomic<bool> &) {
  while (update_answer == nullptr) {
    std::this_thread::yield();
  }
  return *update_answer.exchange(nullptr);
}

namespace patches::background_folder_scan {
void configure(PersistentParseCache *) {}
bool begin(const std::filesystem::path &, std::function<void(bool)>) {
  return false;
}
Status status() { return folder_scan; }
void request_cancel() { folder_scan.active = false; }
void poll_completion() {}
void shutdown() {}
} // namespace patches::background_folder_scan

namespace {

class Hash {
public:
  template <typename T> void add(T value) {
    unsigned char bytes[sizeof(T)];
    std::memcpy(bytes, &value, sizeof(T));
    for (const auto byte : bytes) {
      value_ = (value_ ^ byte) * 16777619u;
    }
  }
  /// To 1/64 pixel, from `origin`.
  void add(ImVec2 position, ImVec2 origin) {
    add(static_cast<int>(std::lround((position.x - origin.x) * 64.0f)));
    add(static_cast<int>(std::lround((position.y - origin.y) * 64.0f)));
  }
  std::uint32_t value() const { return value_; }

private:
  std::uint32_t value_ = 2166136261u;
};

/// Which character stands where in the fonts' texture: its place there follows
/// from which were drawn before it.
class Characters {
public:
  Characters() {
    const ImFontAtlas &atlas = *ImGui::GetIO().Fonts;
    texture = atlas.TexData;
    cells_.resize(static_cast<std::size_t>(texture->Width) * texture->Height);
    auto &fonts = atlas.Builder->BakedPool;
    for (int i = 0; i < fonts.Size; ++i) {
      for (const ImFontGlyph &glyph : fonts[i].Glyphs) {
        const int size = static_cast<int>(std::lround(fonts[i].Size * 8.0f));
        for (int y = row(glyph.V0); glyph.Visible && y <= row(glyph.V1); ++y) {
          for (int x = column(glyph.U0); x <= column(glyph.U1); ++x) {
            cells_[index(x, y)] = glyph.Codepoint * 8192u + size;
          }
        }
      }
    }
  }
  /// 0 where there is none.
  std::uint32_t at(ImVec2 uv) const {
    return cells_[index(column(uv.x), row(uv.y))];
  }

  const ImTextureData *texture;

private:
  int column(float u) const {
    return static_cast<int>(std::lround(u * texture->Width));
  }
  int row(float v) const {
    return static_cast<int>(std::lround(v * texture->Height));
  }
  std::size_t index(int x, int y) const {
    return static_cast<std::size_t>(std::clamp(y, 0, texture->Height - 1)) *
               texture->Width +
           std::clamp(x, 0, texture->Width - 1);
  }
  std::vector<std::uint32_t> cells_;
};

/// A window's name without its title and the IDs ImGui puts in it.
std::string plain_name(std::string name) {
  if (const auto id = name.rfind("###"); id != std::string::npos) {
    name.erase(0, id + 3);
  }
  static const std::regex hash("_?[0-9A-Fa-f]{8}(?=/|$)");
  return std::regex_replace(name, hash, "");
}

/// A line for each window drawn in the last frame, the undermost first.
void write_windows(const std::string &step) {
  const Characters characters;
  std::map<std::string, int> count;
  for (const ImDrawList *list : ImGui::GetDrawData()->CmdLists) {
    std::string name = plain_name(list->_OwnerName);
    if (const int number = ++count[name]; number > 1) {
      name += " (" + std::to_string(number) + ")";
    }
    const ImGuiWindow *window = ImGui::FindWindowByName(list->_OwnerName);
    const ImVec2 at = window != nullptr ? window->Pos : ImVec2();
    const ImVec2 size = window != nullptr ? window->Size : ImVec2();
    Hash places;
    Hash colours;
    Hash text;
    Hash commands;
    int letters = 0;
    for (const ImDrawCmd &command : list->CmdBuffer) {
      const bool image = command.TexRef._TexData != characters.texture;
      const ImVec4 &clip = command.ClipRect;
      commands.add(ImVec2(clip.x, clip.y), at);
      commands.add(ImVec2(clip.z, clip.w), at);
      commands.add(command.ElemCount);
      commands.add(image);
      commands.add(command.UserCallback != nullptr);
      for (unsigned int i = 0; i < command.ElemCount; ++i) {
        const ImDrawVert &vertex =
            list->VtxBuffer[command.VtxOffset +
                            list->IdxBuffer[command.IdxOffset + i]];
        places.add(vertex.pos, at);
        colours.add(vertex.col);
        if (image) {
          text.add(vertex.uv);
        } else if (const auto character = characters.at(vertex.uv)) {
          text.add(character);
          ++letters;
        }
      }
    }
    std::printf("%s | %s | at=%g,%g size=%g,%g vertices=%d indices=%d "
                "commands=%d letters=%d places=%08x colours=%08x text=%08x "
                "clips=%08x\n",
                step.c_str(), name.c_str(), at.x, at.y, size.x, size.y,
                list->VtxBuffer.Size, list->IdxBuffer.Size,
                list->CmdBuffer.Size, letters / 6, places.value(),
                colours.value(), text.value(), commands.value());
  }
}

/// Where the pointer is over nothing.
constexpr ImVec2 kAway(-FLT_MAX, -FLT_MAX);

constexpr const char *kEditor = "###Patch Editor";
constexpr const char *kLibrary = "###Patch Browser";
constexpr const char *kLab = "###Patch Lab";
constexpr const char *kKeyboard = "###Soft Keyboard";
constexpr const char *kPreferences = "###Preferences";

class Stage : public DrawnApp {
public:
  Stage(std::string scene, ImVec2 size)
      : DrawnApp(size), scene_(std::move(scene)) {
    const auto folder = app.root / "patches";
    write_patch_file(folder / "Bass" / "deep.dmp", 0);
    write_patch_file(folder / "Bass" / "pluck.dmp", 2);
    write_patch_file(folder / "solo.ginpkg", 4);
    write_text(folder / "bank.opm", bank_of({5, 6, 7}));
    fake_desktop.bin = app.root / "bin";
    add_workspace_folder(folder);
    session.initialize_patch_defaults();
    CHECK(app.services.audio_manager.initialize(44100));
    open("patches/solo.ginpkg");
  }

  patches::PatchSession &session = app.services.patch_session;
  PreferenceManager::UIPreferences &prefs = app.state.prefs;

  ym2612::ChannelInstrument &instrument() {
    return session.current_patch().instrument;
  }

  void add_workspace_folder(const std::filesystem::path &folder) {
    CHECK(app.services.preference_manager.add_workspace_folder(folder));
    session.sync_workspace();
  }

  /// Writes what is drawn once it is still.
  void shot(const std::string &name, int after_frames = 4) {
    frames(after_frames);
    const std::string step = scene_ + "/" + name;
    write_windows(step);
    write_patch(step);
  }

  /// The `nth` item called `name` in a window whose name has `window` in it, as
  /// the last frame had it.
  ImRect find(std::string_view name, std::string_view window = "",
              int nth = 0) {
    for (const ImGuiItem &item : imgui_items()) {
      if (item.is(name) && item.rect.GetArea() > 0.0f &&
          item.window.find(window) != std::string::npos && nth-- == 0) {
        return item.rect;
      }
    }
    std::printf(
        "%s | missing | item=%s\n", scene_.c_str(),
        std::regex_replace(std::string(name), std::regex(" "), "_").c_str());
    return ImRect(kAway, kAway);
  }

  /// Whether find() finds it.
  bool has(std::string_view name, std::string_view window) {
    return std::ranges::any_of(imgui_items(), [&](const ImGuiItem &item) {
      return item.is(name) && item.rect.GetArea() > 0.0f &&
             item.window.find(window) != std::string::npos;
    });
  }

  void hover(std::string_view name, std::string_view window = "", int nth = 0) {
    point_at(find(name, window, nth).GetCenter());
  }
  void leave() { point_at(kAway); }

  void click_at(ImVec2 at, ImGuiMouseButton button = ImGuiMouseButton_Left) {
    point_at(at);
    hold(true, button);
    hold(false, button);
    leave();
    frame();
  }
  void click(std::string_view name, std::string_view window = "", int nth = 0) {
    click_at(find(name, window, nth).GetCenter());
  }
  void right_click(std::string_view name, std::string_view window = "") {
    click_at(find(name, window).GetCenter(), ImGuiMouseButton_Right);
  }
  /// Beside an operator's graph, where its frame shows.
  ImVec2 operator_frame(int op) {
    const ImRect graph = find("EnvelopeImage", kEditor, op);
    return ImVec2(graph.Min.x - 4.0f, graph.GetCenter().y);
  }
  /// Points at a handle of an operator's graph, which is there only while no
  /// other is nearer to the pointer.
  void hover_handle(std::string_view name, int op) {
    const ImRect graph = find("EnvelopeImage", kEditor, op);
    for (float y = 0.1f; y < 1.0f; y += 0.2f) {
      for (float x = 0.025f; x < 1.0f; x += 0.05f) {
        point_at(ImVec2(graph.Min.x + graph.GetWidth() * x,
                        graph.Min.y + graph.GetHeight() * y));
        for (const ImGuiItem &item : imgui_items()) {
          if (item.is(name) && graph.Overlaps(item.rect)) {
            point_at(item.rect.GetCenter());
            return;
          }
        }
      }
    }
    find(name, kEditor);
    leave();
  }
  /// Shows the item under the pointer pointed at, then held and moved by
  /// `travel`.
  void shoot_drag(const std::string &name, ImVec2 travel) {
    const ImVec2 from = ImGui::GetIO().MousePos;
    const auto shoot = [&](const std::string &how) {
      shot(name + how, 0);
      shot(name + how + ", a frame later", 1);
      shot(name + how + ", still");
    };
    shoot(" pointed at");
    hold(true);
    point_at(ImVec2(from.x + travel.x, from.y + travel.y));
    shoot(" held");
    hold(false);
    leave();
    shoot(" let go");
  }
  /// Selects OP1 to OP4 by `slots`.
  void select(std::initializer_list<int> slots) {
    press(ImGuiKey_Escape);
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
    for (const int slot : slots) {
      click_at(operator_frame(slot));
    }
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
    frame();
  }
  /// Holds the keys at `places` as typing sees them, and lets go of the rest.
  void hold_keys(std::initializer_list<SDL_Scancode> places) {
    auto *keys = const_cast<bool *>(SDL_GetKeyboardState(nullptr));
    std::fill_n(keys, static_cast<int>(SDL_SCANCODE_COUNT), false);
    for (const SDL_Scancode place : places) {
      keys[place] = true;
    }
    frame();
    app.transport->render_ac_peak(735);
  }
  /// The patch or the bank's instrument listed at `path`, in an editor of its
  /// own.
  void open(const std::string &path) {
    if (const auto document = session.open_path(app.root / path, true)) {
      app::reveal_document(app.context, *document);
    }
    frames(3);
  }
  void type(const char *text) {
    ImGui::GetIO().AddInputCharactersUTF8(text);
    frames(2);
  }

  void finish() {
    int steps = 0;
    for (; app.services.history().can_undo(); ++steps) {
      app::undo(app.context);
    }
    write_patch(scene_ + "/undone " + std::to_string(steps));
  }

private:
  static void write_patch_file(const std::filesystem::path &path,
                               int algorithm) {
    auto patch = make_patch(algorithm);
    patch.instrument.feedback = 3;
    std::uint8_t op = 0;
    for (auto &settings : patch.instrument.operators) {
      settings.attack_rate = 28 - op * 4;
      settings.decay_rate = 14;
      settings.sustain_level = 3 + op;
      settings.sustain_rate = 6;
      settings.release_rate = 7;
      settings.total_level = 40 - op * 8;
      settings.multiple = ++op;
    }
    std::filesystem::create_directories(path.parent_path());
    CHECK(formats::write_patch(patch, path));
  }

  static std::string bank_of(std::initializer_list<int> algorithms) {
    std::string text = "//MiOPMdrv\n";
    int index = 0;
    for (const int algorithm : algorithms) {
      const auto number = std::to_string(algorithm);
      text += "@:" + std::to_string(index++) + " voice " + number +
              "\nCH: 64 3 " + number + " 1 2 120 0\n";
      for (const char *op : {"M1", "C1", "M2", "C2"}) {
        text += op + std::string(": 28 12 5 7 4 20 1 3 2 0 0\n");
      }
    }
    return text;
  }

  void write_patch(const std::string &step) {
    Hash patch;
    const auto &current = session.current_patch();
    const nlohmann::json data{{"name", current.name},
                              {"channel", current.channel},
                              {"instrument", current.instrument}};
    for (const char c : data.dump()) {
      patch.add(c);
    }
    std::string undo(app.services.history().undo_label());
    std::replace(undo.begin(), undo.end(), ' ', '_');
    std::printf("%s | (patch) | patch=%08x undo=%s documents=%zu\n",
                step.c_str(), patch.value(), undo.c_str(),
                session.documents().size());
  }

  std::string scene_;
};

void algorithms(Stage &s) {
  for (int algorithm = 0; algorithm < 8; ++algorithm) {
    s.instrument().algorithm = static_cast<std::uint8_t>(algorithm);
    s.shot("algorithm " + std::to_string(algorithm));
  }
}

void operators(Stage &s) {
  s.click_at(s.operator_frame(1));
  s.shot("one selected");
  ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, true);
  s.click_at(s.operator_frame(2));
  ImGui::GetIO().AddKeyEvent(ImGuiMod_Shift, false);
  s.shot("two selected");
  s.click("SSG-EG", kEditor, 1);
  s.shot("SSG-EG on both");
  s.hover("AR##Attack Rate", kEditor, 1);
  s.shot("slider pointed at", 60);
  const ImVec2 from = s.find("DR##Decay Rate", kEditor, 1).GetCenter();
  s.point_at(from);
  s.hold(true);
  s.point_at(ImVec2(from.x, from.y - 40.0f));
  s.shot("slider held");
  s.hold(false);
  s.leave();
  s.click_at(s.operator_frame(3), ImGuiMouseButton_Right);
  s.shot("menu");
  s.click("Mute OP4");
  s.shot("one muted");
  s.press(ImGuiKey_C, {ImGuiMod_Ctrl});
  s.click_at(s.operator_frame(0));
  s.press(ImGuiKey_V, {ImGuiMod_Ctrl});
  s.shot("one pasted");
}

void operator_drag(Stage &s) {
  const ImVec2 from = s.operator_frame(0);
  const ImVec2 to = s.operator_frame(2);
  s.point_at(from);
  s.hold(true);
  s.point_at(ImVec2(from.x, from.y + 20.0f));
  s.point_at(to);
  s.shot("over another");
  s.hold(false);
  s.leave();
  s.shot("swapped");
}

void envelope(Stage &s) {
  s.click_at(s.operator_frame(0));
  const ImRect graph = s.find("EnvelopeImage", kEditor);
  for (const float x : {0.05f, 0.6f, 0.9f, 0.35f}) {
    s.point_at(ImVec2(graph.Min.x + graph.GetWidth() * x,
                      graph.Min.y + graph.GetHeight() * 0.7f));
    s.shot("pointed at " + std::to_string(std::lround(x * 100.0f)));
  }
  s.hover("sustain_rate", kEditor);
  s.hold(true);
  s.point_at(graph.GetCenter());
  s.shot("handle held");
  s.hold(false);
}

constexpr const char *kEnvelopeSliders[] = {
    "TL##Total Level",   "AR##Attack Rate",  "DR##Decay Rate",
    "SL##Sustain Level", "SR##Sustain Rate", "RR##Release Rate"};
constexpr const char *kEnvelopeHandles[] = {"attack_peak", "decay_knee",
                                            "sustain_rate", "release_rate"};

void operator_sliders(Stage &s) {
  s.select({1, 2, 3});
  for (const char *slider : kEnvelopeSliders) {
    s.hover(slider, kEditor, 1);
    s.shoot_drag(slider, ImVec2(0.0f, 25.0f));
  }
  s.click("SSG-EG", kEditor, 1);
  for (const char *slider :
       {"SSG EG Type", "Key Scale", "Multiple", "Detune"}) {
    s.hover(slider, kEditor, 1);
    s.shoot_drag(slider, ImVec2(20.0f, 0.0f));
  }
  s.select({});
  s.hover("SL##Sustain Level", kEditor, 0);
  s.shoot_drag("one alone", ImVec2(0.0f, -25.0f));
  s.hover("SSG EG Type", kEditor, 0);
  s.shoot_drag("disabled", ImVec2(20.0f, 0.0f));
  s.prefs.multi_operator_edit_absolute = true;
  s.select({0, 3});
  s.hover("TL##Total Level", kEditor, 0);
  s.shoot_drag("the same on both", ImVec2(0.0f, 25.0f));
  s.session.playback().operator_enable[3] = false;
  s.hover("DR##Decay Rate", kEditor, 0);
  s.shoot_drag("one of two muted", ImVec2(0.0f, 25.0f));
  s.hover("DR##Decay Rate", kEditor, 3);
  s.shoot_drag("muted", ImVec2(0.0f, 25.0f));
}

void envelope_handles(Stage &s) {
  s.select({0, 2});
  for (const char *handle : kEnvelopeHandles) {
    s.hover_handle(handle, 0);
    s.shoot_drag(handle, ImVec2(15.0f, 10.0f));
  }
  s.hover_handle("decay_knee", 1);
  s.shoot_drag("one alone", ImVec2(15.0f, 10.0f));
  s.instrument().operators[0].ssg_enable = true;
  for (const char *handle : kEnvelopeHandles) {
    s.hover_handle(handle, 0);
    s.shoot_drag(std::string("SSG-EG ") + handle, ImVec2(-10.0f, 10.0f));
  }
}

void patch_sliders(Stage &s) {
  constexpr const char *kSliders[] = {"Feedback", "Algorithm",
                                      "Amplitude Modulation Sensitivity",
                                      "Frequency Modulation Sensitivity"};
  for (const bool lfo : {false, true}) {
    s.session.playback().lfo_enable = lfo;
    for (const char *slider : kSliders) {
      s.hover(slider, kEditor);
      s.shoot_drag(slider + std::string(lfo ? " with" : " without") + " LFO",
                   ImVec2(25.0f, 0.0f));
    }
  }
  s.hover(ICON_MEGATOY_UNDO "##undo");
  s.shot("undo pointed at", 60);
}

void save_buttons(Stage &s) {
  s.hover("Save Version", kEditor);
  s.shot("nothing to save", 60);
  s.hold(true);
  s.shot("nothing to save, pressed");
  s.hold(false);
  s.hover(ICON_MEGATOY_REDO "##redo");
  s.shot("nothing to do again", 60);
  s.instrument().feedback = 6;
  s.hover("Save Version", kEditor);
  s.shot("save", 60);
  s.hover("Save As...", kEditor);
  s.shot("save as", 60);
  s.open("patches/Bass/pluck.dmp");
  s.instrument().feedback = 1;
  s.hover("Overwrite", kEditor);
  s.shot("in place", 60);
  app::new_patch(s.app.context);
  s.frames(3);
  s.hover("Save As...", kEditor);
  s.shot("untitled", 60);
}

void rating(Stage &s) {
  const ImVec2 stars = s.find("##rating", kEditor).GetCenter();
  s.point_at(stars);
  s.shoot_drag("three", ImVec2(1.0f, 0.0f));
  s.point_at(stars);
  s.shoot_drag("none", ImVec2(-200.0f, 0.0f));
}

/// At a width for as many columns of operators as the scene has room for.
void columns(Stage &s) {
  s.prefs.show_quick_edit = true;
  s.prefs.show_mml = true;
  s.shot("none selected");
  s.select({0, 2});
  s.shot("two selected");
  for (const char *slider : {"TL##Total Level", "SR##Sustain Rate"}) {
    s.hover(slider, kEditor, 0);
    s.shoot_drag(slider, ImVec2(0.0f, -20.0f));
  }
  s.hover_handle("decay_knee", 0);
  s.shoot_drag("handle", ImVec2(12.0f, 8.0f));
  for (const char *slider : {"AMS", "Amplitude Modulation Sensitivity", "FMS",
                             "ALG", "Algorithm", "Volume", "Release"}) {
    if (!s.has(slider, kEditor)) {
      continue;
    }
    s.hover(slider, kEditor);
    s.shoot_drag(slider, ImVec2(20.0f, 0.0f));
  }
  s.hover("RR##Release Rate", kEditor, 0);
  s.frame();
  s.press(ImGuiKey_Escape);
  s.shot("folded under the pointer");
}

void tools(Stage &s) {
  s.click("Quick Edit");
  s.shot("quick edit");
  const ImVec2 slider = s.find("Brightness", kEditor).GetCenter();
  s.drag(slider, ImVec2(slider.x + 60.0f, slider.y));
  s.shot("brighter");
  s.press(ImGuiKey_Z, {ImGuiMod_Ctrl});
  s.hover(ICON_MEGATOY_REDO "##redo");
  s.shot("undone", 60);
  s.click("MML");
  s.shot("MML");
}

void quick_edit(Stage &s) {
  s.prefs.show_quick_edit = true;
  s.prefs.show_mml = true;
  s.instrument().operators[2].enable = false;
  s.frames(3);
  for (const char *slider :
       {"Volume", "Brightness", "Attack", "Decay", "Release"}) {
    s.hover(slider, kEditor);
    s.shoot_drag(slider, ImVec2(-30.0f, 0.0f));
  }
  const ImRect sketch = s.find("##quick_edit_sketch", kEditor);
  int place = 0;
  for (const float y : {0.2f, 0.5f, 0.8f}) {
    for (const float x : {0.1f, 0.25f, 0.4f, 0.7f, 0.9f}) {
      s.point_at(ImVec2(sketch.Min.x + sketch.GetWidth() * x,
                        sketch.Min.y + sketch.GetHeight() * y));
      s.shoot_drag("sketch " + std::to_string(++place), ImVec2(12.0f, -9.0f));
    }
  }
  s.click("Copy to Clipboard", kEditor);
  s.shot("copied");
  s.click("Quick Edit", kEditor);
  s.shot("MML alone", 30);
}

void wheel(Stage &s) {
  s.point_at(s.operator_frame(0));
  ImGui::GetIO().AddMouseWheelEvent(0.0f, -3.0f);
  s.shot("scrolled", 30);
}

void library(Stage &s) {
  s.shot("one open");
  s.click("patches/Bass", kLibrary);
  s.shot("folder open");
  s.click("patches/Bass/deep.dmp", kLibrary);
  s.shot("patch open");
  s.hover("##rating");
  s.shot("rating pointed at", 60);
  s.click("patches/bank.opm", kLibrary);
  s.click("patches/bank.opm/0_voice 5", kLibrary);
  s.shot("instrument open");
  s.click("##icon", kEditor);
  s.shot("icons");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  for (const char *button :
       {"##add_folder", "##search_button", "##sidebar", "##waveform_switch"}) {
    s.hover(button);
    s.shot(button, 60);
  }
  s.click("##sidebar");
  s.shot("hidden");
}

void library_menus(Stage &s) {
  s.right_click("patches", kLibrary);
  s.shot("top folder's menu");
  s.press(ImGuiKey_Escape);
  s.click("patches/Bass", kLibrary);
  s.right_click("patches/Bass", kLibrary);
  s.shot("folder's menu");
  s.press(ImGuiKey_Escape);
  s.right_click("patches/bank.opm", kLibrary);
  s.shot("bank's menu");
  s.press(ImGuiKey_Escape);
  s.right_click("patches/solo.ginpkg", kLibrary);
  s.shot("package's menu");
  s.press(ImGuiKey_Escape);
  s.right_click("patches/solo.ginpkg/latest", kLibrary);
  s.shot("patch's menu");
  s.hover("Rating", "##Popup");
  s.shot("rating menu", 30);
  s.click(ui::kStarLabels[3], "##Menu");
  s.shot("rated");
  s.instrument().feedback = 5;
  s.right_click("patches/solo.ginpkg/latest", kLibrary);
  s.shot("changed patch's menu");
  s.click("Save Version", "##Popup");
  s.shot("saved");
  s.right_click("patches/solo.ginpkg/latest", kLibrary);
  s.click("Icon...", "##Popup");
  s.shot("icons");
}

void library_prompts(Stage &s) {
  s.right_click("patches", kLibrary);
  s.click("New Patch...");
  s.shot("new patch");
  s.type("a/b");
  s.shot("new patch's name refused");
  s.click("##NewPatchFormat");
  s.shot("new patch's format");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  s.right_click("patches", kLibrary);
  s.click("New Patch...");
  s.frames(3);
  s.type("lead");
  s.shot("new patch named");
  s.click("Create");
  s.shot("new patch created");
  s.right_click("patches", kLibrary);
  s.click("New Folder...");
  s.frames(3);
  s.click("Folder name");
  s.type("s");
  s.shot("new folder");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  s.right_click("patches/solo.ginpkg", kLibrary);
  s.click("Rename...");
  s.shot("rename");
  s.type("a/b");
  s.shot("name refused");
  s.click("Cancel");
  s.right_click("patches/Bass", kLibrary);
  s.click("Move to Bin...");
  s.shot("folder deleted");
  s.click("Move to Bin");
  s.shot("folder in the bin");
  s.right_click("patches/lead.dmp", kLibrary);
  fake_desktop.trash = FakeDesktop::Trash::Missing;
  s.frame();
  s.click("Delete...");
  s.shot("patch deleted for good");
}

void library_search(Stage &s) {
  s.click("##search_button");
  s.shot("search");
  s.type("de");
  s.shot("one found");
  s.type("x");
  s.shot("none found");
  s.click(ICON_MEGATOY_XMARK "##clear_search");
  s.click("##stars");
  s.shot("rated");
  s.type("bass");
  s.shot("rated and named");
  s.press(ImGuiKey_Escape);
  s.shot("search left");
  s.press(ImGuiKey_F, {ImGuiMod_Ctrl});
  s.shot("search by key");
  s.type("Bass");
  s.shot("found by key");
}

void library_drag(Stage &s) {
  const ImVec2 from = s.find("patches/solo.ginpkg", kLibrary).GetCenter();
  s.point_at(from);
  s.hold(true);
  s.point_at(ImVec2(from.x, from.y - 10.0f));
  s.hover("patches/Bass", kLibrary);
  s.shot("over a folder");
  s.shot("folder sprung open", 60);
  s.hold(false);
}

void patch_lab(Stage &s) {
  s.click("##patch_lab_switch");
  s.shot("random");
  s.click("##generate");
  s.shot("random made");
  s.click("##row", kLab, 1);
  s.click("##generate");
  s.shot("mutated");
  s.click("##row", kLab, 2);
  s.shot("mix");
  s.click("##slot", kLab, 0);
  s.shot("source list");
  s.click("patches/solo.ginpkg/latest", "##Combo");
  s.click("##slot", kLab, 1);
  s.click("patches/Bass/deep.dmp", "##Combo");
  s.click("Blend", kLab);
  s.shot("blend");
  s.click("##generate");
  s.shot("blended");
  s.click("##row", kLab, 3);
  s.shot("result chosen");
}

void patch_lab_settings(Stage &s) {
  s.click("##patch_lab_switch");
  s.click("##row", kLab, 1);
  for (const char *slider : {"Variation Depth", "Probability"}) {
    s.hover(slider, kLab);
    s.shoot_drag(slider, ImVec2(150.0f, 0.0f));
  }
  s.click("Allow algorithm change", kLab);
  s.click("##generate");
  s.shot("mutated");
  s.click("##row", kLab, 2);
  s.hover("##slot", kLab, 0);
  s.shot("no source", 60);
  s.click("##slot", kLab, 0);
  s.type("s");
  s.shot("sources found");
  s.press(ImGuiKey_Backspace);
  s.shot("every source");
  const std::string document = std::to_string(s.session.active_document_id());
  s.click("##row", "##Combo", 0);
  s.hover("##slot", kLab, 0);
  s.shot("a document " + document, 60);
  const ImVec2 from = s.find("patches/bank.opm", kLibrary).GetCenter();
  s.click_at(from);
  const ImVec2 row = s.find("patches/bank.opm/0_voice 5", kLibrary).GetCenter();
  s.point_at(row);
  s.hold(true);
  s.point_at(ImVec2(row.x, row.y - 10.0f));
  s.hover("##slot", kLab, 1);
  s.shot("dragged over a slot");
  s.hold(false);
  s.leave();
  s.click("Blend", kLab);
  s.click("Interpolate algorithm", kLab);
  s.hover("Blend##amount", kLab);
  s.shoot_drag("amount", ImVec2(150.0f, 0.0f));
  s.click("##generate");
  s.shot("blended");
  s.click("Pick", kLab);
  s.click("##generate");
  s.shot("picked");
  s.click("##row", kLab, 4);
  s.shot("blend chosen");
  s.click("##row", kLab, 5);
  s.shot("mutation chosen");
  s.click("##row", kLab, 2);
  s.click("##slot", kLab, 1);
  s.click("patches/Bass/deep.dmp", "##Combo");
  write_text(s.app.root / "patches" / "Bass" / "deep.dmp", "unreadable");
  s.click("##generate");
  s.shot("unreadable source");
}

void preferences(Stage &s) {
  s.app.state.open_preferences = true;
  s.shot("appearance");
  s.click("Theme", kPreferences);
  s.shot("themes");
  s.press(ImGuiKey_Escape);
  s.click("Interface scale", kPreferences);
  s.shot("scales");
  s.press(ImGuiKey_Escape);
  const char *pages[] = {"library", "editor", "sound", "MIDI", "keyboard"};
  for (int page = 0; page < 5; ++page) {
    s.click("##page", kPreferences, page + 1);
    s.shot(pages[page]);
  }
  s.click("Use custom keys", kPreferences);
  s.shot("custom keys");
  s.click("##piano", kPreferences);
  s.shot("key waited for");
  s.prefs.midi_keyboard_layout =
      static_cast<int>(ui::TypingKeyboardLayout::TwoKeyboards);
  s.shot("two keyboards");
}

/// Picks one of the choices in each of Preferences' lists.
void preference_lists(Stage &s) {
  s.app.transport->default_frames = 512;
  s.app.state.open_preferences = true;
  s.frames(3);
  struct {
    int page;
    const char *list;
    const char *choice;
  } const picks[] = {
      {2, "Multi-operator edit",
       "Absolute (set every selected operator to the same value)"},
      {3, "Core", "ymfm (fast)"},
      {3, "Chip", "YM3438 (Model 2, clean)"},
      {3, "Buffer size", "1024 frames"},
      {5, "Layout", "Two Keyboards"},
      {0, "Theme", "ImGui Light"},
      {0, "Interface scale", "125%"},
  };
  for (const auto &pick : picks) {
    s.click("##page", kPreferences, pick.page);
    s.click(pick.list, kPreferences);
    s.shot(pick.list);
    s.click(pick.choice, "##Combo");
    s.shot(pick.choice);
  }
}

void keyboard(Stage &s) {
  s.click("##Key", kKeyboard);
  s.click("##Scale", kKeyboard);
  s.shot("scales");
  s.press(ImGuiKey_Escape);
  s.prefs.midi_keyboard_layout =
      static_cast<int>(ui::TypingKeyboardLayout::TwoKeyboards);
  s.shot("two keyboards");
  s.click("##octave_up", kKeyboard);
  s.shot("octave up");
}

void keyboard_settings(Stage &s) {
  const auto pick = [&s](const char *list, const char *item) {
    s.click(list, kKeyboard);
    s.click(item, "##Combo");
    s.shot(item);
  };
  pick("##Scale", "Major (Ionian)");
  pick("##Key", "F#");
  s.hold_keys({SDL_SCANCODE_A, SDL_SCANCODE_D});
  s.shot("typed", 1);
  s.hold_keys({SDL_SCANCODE_PERIOD});
  s.shot("octave typed");
  s.hold_keys({});
  pick("##Scale", "Hirajoshi");
  pick("##Key", "A#");
  s.hover("##Typing", kKeyboard);
  s.shoot_drag("octave", ImVec2(30.0f, 0.0f));
  s.prefs.midi_keyboard_layout =
      static_cast<int>(ui::TypingKeyboardLayout::TwoKeyboards);
  s.shot("two keyboards");
  s.hover("##Typing", kKeyboard, 1);
  s.shoot_drag("lowest octave", ImVec2(-200.0f, 0.0f));
  s.hover("##octave_down", kKeyboard, 1);
  s.shot("none lower", 60);
  s.click("##octave_up", kKeyboard, 1);
  s.shot("bars stacked");
  pick("##Scale", "Chromatic");
  // As an older file may have them.
  s.prefs.midi_keyboard_scale = 99;
  s.prefs.midi_keyboard_key = -3;
  s.prefs.midi_keyboard_typing_octave = 12;
  s.prefs.midi_keyboard_typing_upper_octave = -1;
  s.shot("out of range");
  pick("##Key", "D");
  s.click("##soft_keyboard_switch");
  s.hold_keys({SDL_SCANCODE_Z});
  s.shot("typed unseen", 1);
  s.hold_keys({});
}

/// Holds a key of the soft keyboard while `frames` are drawn and heard.
void play_note(Stage &s, int frames) {
  s.point_at(s.find("KeyboardScroll", kKeyboard).GetCenter());
  s.hold(true);
  for (; frames > 0; --frames) {
    s.app.transport->render_ac_peak(735);
    s.frame();
  }
}

void sound(Stage &s) {
  play_note(s, 30);
  s.shot("note held", 1);
  s.hold(false);
  s.leave();
  s.app.transport->render_ac_peak(44100);
  s.shot("quiet", 30);
}

void footer(Stage &s) {
  const char *const buttons[] = {"##lfo", "##operators", "##audio_load"};
  for (const char *button : buttons) {
    s.click(button, "##footer_bar");
    s.shot(button);
    s.press(ImGuiKey_Escape);
  }
  s.hover("##audio_load", "##footer_bar");
  s.shot("load pointed at", 60);
  s.click("##operators", "##footer_bar");
  for (const char *op : {"OP2", "OP4"}) {
    s.click(op, "##Popup");
  }
  s.shot("carriers muted");
  s.press(ImGuiKey_Escape);
  s.click("##lfo", "##footer_bar");
  s.click("LFO Enabled", "##Popup");
  s.hover("Frequency", "##Popup");
  s.shoot_drag("LFO's rate", ImVec2(20.0f, 0.0f));
  s.press(ImGuiKey_Escape);
  s.click("##soft_keyboard_switch");
  s.shot("no keyboard");
  s.click("##waveform_switch");
  s.shot("no footer panels");
}

void menus(Stage &s) {
  s.click("##main_menu_button");
  s.shot("menu");
  for (const char *menu : {"megatoy", "File", "Edit", "View"}) {
    s.hover(menu, "##Popup");
    s.shot(menu, 30);
  }
  s.hover("File", "##Popup");
  s.frames(30);
  s.hover("Remove Folder", "##Menu");
  s.shot("folders", 30);
}

/// Opens one of the menu button's menus.
void open_menu(Stage &s, const char *menu) {
  s.click(s.prefs.show_patch_selector ? "##main_menu_button"
                                      : "##main_menu_tab");
  s.click(menu, "##Popup");
  s.frames(3);
}

void menu_choices(Stage &s) {
  open_menu(s, "Edit");
  s.hover("Copy Operator", "##Menu");
  s.shot("operator needed");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  s.click_at(s.operator_frame(0));
  s.click("SSG-EG", kEditor, 0);
  open_menu(s, "Edit");
  s.shot("one selected");
  s.click("Copy OP1", "##Menu");
  s.click_at(s.operator_frame(2));
  open_menu(s, "Edit");
  s.shot("one copied");
  s.click("Paste to OP3", "##Menu");
  s.shot("one pasted");
  for (const char *item : {"Undo Paste to OP3", "Redo Paste to OP3"}) {
    open_menu(s, "Edit");
    s.shot(item);
    s.click(item, "##Menu");
    s.shot(item + std::string(" done"));
  }
  for (const char *item :
       {ui::LIBRARY_TITLE, ui::PATCH_LAB_TITLE, ui::SOFT_KEYBOARD_TITLE,
        ui::WAVEFORM_TITLE, "Reset to Default Layout"}) {
    open_menu(s, "View");
    s.click(item, "##Menu");
    s.shot(item);
  }
  for (const char *item : {"Save Version", "New Patch", "Close Patch"}) {
    open_menu(s, "File");
    s.click(item, "##Menu");
    s.shot(item);
  }
  open_menu(s, "File");
  s.click("Remove Folder", "##Menu");
  s.frames(3);
  s.click((s.app.root / "patches").string(), "##Menu_01");
  s.shot("folder removed");
}

void about(Stage &s) {
  s.click("##main_menu_button");
  s.click("megatoy", "##Popup");
  s.click("About megatoy", "##Menu");
  s.shot("about");
  s.click("SDL3");
  s.shot("license");
  const update::UpdateCheckResult answers[] = {
      {true, true, "v9.9.9", "https://example.com"},
      {true, false},
      {.error_message = "No answer."}};
  for (const auto &answer : answers) {
    s.click("Check for Updates");
    s.shot("asked for updates");
    update_answer = &answer;
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    s.shot("updates");
  }
  s.click("Change Log");
  s.shot("change log");
}

void change_log(Stage &s) {
  s.click("##main_menu_button");
  s.click("megatoy", "##Popup");
  s.click("Change Log...", "##Menu");
  s.shot("change log");
}

void documents(Stage &s) {
  for (const char *path : {"patches/solo.ginpkg", "patches/Bass/deep.dmp"}) {
    s.open(path);
    s.instrument().feedback = 5;
  }
  s.shot("two changed");
  s.click("##open_patches");
  s.shot("open patches");
  s.press(ImGuiKey_Escape);
  s.session.active_document().set_disk_version(make_patch(1));
  s.shot("one written by another program");
  s.click("##main_menu_button");
  s.click("File", "##Popup");
  s.click("Close Patch", "##Menu");
  s.shot("closing a changed one");
  s.click("Discard Changes");
  s.shot("discarded");
}

void open_patches(Stage &s) {
  s.app.state.open_preferences = true;
  s.open("patches/Bass/pluck.dmp");
  s.instrument().feedback = 5;
  s.click("patches/bank.opm", kLibrary);
  s.click("patches/bank.opm/0_voice 5", kLibrary);
  const auto row = [&s](const char *name, int nth) {
    s.click("##open_patches");
    s.hover(name, "##Popup", nth);
  };
  for (int nth = 0; nth < 4; ++nth) {
    row("##row", nth);
    s.shot("row " + std::to_string(nth));
    s.press(ImGuiKey_Escape);
  }
  row("##row", 1);
  s.hover("##close", "##Popup", 1);
  s.shot("close pointed at");
  s.hold(true);
  s.hold(false);
  s.leave();
  s.shot("closed");
  for (int nth = 0; nth < 4; ++nth) {
    row("##row", nth);
    s.hold(true);
    s.hold(false);
    s.leave();
    s.shot("chosen " + std::to_string(nth));
  }
}

void dialogs(Stage &s) {
  s.app.state.confirmation_state = {
      true, "2 patches have unsaved changes. Do you want to discard them and "
            "exit?"};
  s.shot("quit with changes");
  s.click("Cancel");
  const auto ask = [&s](const char *title, const char *confirm) {
    s.app.state.danger_confirmation = {title, "Message", confirm, [] {}};
  };
  ask("Title", "Do It");
  s.shot("danger");
  s.hover("Cancel");
  ask("Title", "Do Something Else Entirely");
  s.shot("asked again");
  ask("Another", "Do It");
  s.shot("asked another");
  s.click("Do It");
  s.shot("answered");

  std::filesystem::create_directory(s.app.root / "other");
  write_text(s.app.root / "other" / "solo.tfi", "");
  s.add_workspace_folder(s.app.root / "other");
  auto &duplicate = s.app.state.patch_duplicate_state;
  duplicate.patch = make_patch(1);
  duplicate.dialog = {"solo copy", ".dmp", s.app.root / "patches"};
  s.shot("duplicate");
  s.type("solo");
  s.click("Filename");
  s.shot("formats");
  s.click(formats::save_formats()[3].display_name(), "##Combo");
  s.shot("other format");
  s.click("Folder");
  s.shot("folders");
  s.click("other", "##Combo");
  s.shot("duplicate would overwrite");
  s.click("##patch_save_stem");
  s.press(ImGuiKey_A, {ImGuiMod_Ctrl});
  s.press(ImGuiKey_Backspace);
  s.shot("name wanted");
  s.type("a/b");
  s.shot("name refused");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  s.shot("not duplicated");
  duplicate.dialog = {"again", ".tfi", s.app.root / "other"};
  s.frames(3);
  s.press(ImGuiKey_Enter);
  s.shot("duplicated");

  ui::os_file_drop::add(s.app.root / "patches" / "bank.opm");
  ui::os_file_drop::complete();
  s.shot("bank dropped");
  s.click("Instrument");
  s.shot("instruments");
  s.click("voice 6", "##Combo");
  s.shot("instrument picked");
  s.click("Load");
  s.shot("instrument loaded");

  folder_scan = {true, 12, 0, "patches"};
  s.shot("folder scanned", 20);
  folder_scan.containers_parsed = 3;
  s.shot("banks scanned");
  s.click("Cancel");
  s.shot("scan cancelled");
}

void toasts(Stage &s) {
  megatoy::status::info("Info", megatoy::status::lasts::kLong,
                        {"Action", [] {}});
  megatoy::status::success("Success");
  megatoy::status::warning("Warning");
  megatoy::status::error("Error");
  s.shot("four");
  s.shot("one gone", 60 * 7);
}

/// The windows at once, for a look or a size other than the usual.
void tour(Stage &s) {
  s.prefs.show_quick_edit = true;
  s.prefs.show_mml = true;
  s.click_at(s.operator_frame(0));
  s.shot("editor");
  s.open("patches/Bass/deep.dmp");
  s.shot("library");
  play_note(s, 10);
  s.shot("sound", 1);
  s.hold(false);
  s.leave();
  s.click("##patch_lab_switch");
  s.shot("lab");
  s.click(ui::layouts::window_is_narrow() ? "##main_menu_tab"
                                          : "##main_menu_button");
  s.click("File", "##Popup");
  s.shot("menus");
  s.press(ImGuiKey_Escape);
  s.press(ImGuiKey_Escape);
  s.app.state.open_preferences = true;
  s.shot("preferences");
  s.app.state.confirmation_state = {
      true, "You have unsaved changes. Do you want to discard them and exit?"};
  s.shot("dialog");
}

void dark(Stage &s) {
  s.window.gui.set_theme(ui::styles::ThemeId::ImGuiDark);
  tour(s);
}
void light(Stage &s) {
  s.window.gui.set_theme(ui::styles::ThemeId::ImGuiLight);
  tour(s);
}
void large(Stage &s) {
  s.window.gui.apply_ui_scale(1.5f);
  s.reset_layout();
  s.frames(5);
  tour(s);
}
void phone(Stage &s) {
  tour(s);
  s.press(ImGuiKey_Escape);
  s.click("##folded_library");
  s.shot("folded library");
}

struct Scene {
  const char *name;
  void (*play)(Stage &stage);
  ImVec2 size{1600, 1000};
};

const Scene kScenes[] = {
    {"algorithms", algorithms},
    {"operators", operators},
    {"operator drag", operator_drag},
    {"envelope", envelope},
    {"operator sliders", operator_sliders},
    {"envelope handles", envelope_handles},
    {"patch sliders", patch_sliders},
    {"save buttons", save_buttons},
    {"rating", rating},
    {"one column", columns, {390, 2600}},
    {"two columns", columns, {1000, 1800}},
    {"four columns", columns, {1900, 1200}},
    {"tools", tools, {1600, 1400}},
    {"quick edit", quick_edit, {1600, 1400}},
    {"wheel", wheel, {1600, 700}},
    {"library", library},
    {"library menus", library_menus},
    {"library prompts", library_prompts},
    {"library search", library_search},
    {"library drag", library_drag},
    {"patch lab", patch_lab, {1600, 1400}},
    {"patch lab settings", patch_lab_settings, {1600, 1400}},
    {"preferences", preferences},
    {"preference lists", preference_lists},
    {"keyboard", keyboard},
    {"keyboard settings", keyboard_settings},
    {"sound", sound},
    {"footer", footer},
    {"menus", menus},
    {"menu choices", menu_choices},
    {"about", about},
    {"change log", change_log},
    {"documents", documents},
    {"open patches", open_patches},
    {"dialogs", dialogs},
    {"toasts", toasts},
    {"dark", dark},
    {"light", light},
    {"large", large, {2400, 1500}},
    {"phone", phone, {390, 844}},
};

} // namespace

int main(int argc, char **argv) {
  // For the checks in tests/support.
  doctest::Context context;
  context.setAsDefaultForAssertsOutOfTestCases();
  // The app's own messages stay out of what is written.
  std::cout.rdbuf(std::cerr.rdbuf());
  for (const Scene &scene : kScenes) {
    if (argc < 2) {
      std::puts(scene.name);
    } else if (std::string_view(argv[1]) == scene.name) {
      Stage stage(scene.name, scene.size);
      scene.play(stage);
      stage.finish();
    }
  }
}
