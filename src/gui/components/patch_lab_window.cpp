#include "patch_lab_window.hpp"
#include "gui/app_window.hpp"

#include "app/document_actions.hpp"
#include "app/drop_actions.hpp"
#include "app/services.hpp"
#include "common.hpp"
#include "gui/areas.hpp"
#include "gui/components/centred_glyph.hpp"
#include "gui/components/instrument_icon_picker.hpp"
#include "gui/components/menu_rows.hpp"
#include "gui/components/side_list.hpp"
#include "gui/fonts/megatoy_icons.hpp"
#include "gui/os_file_drop.hpp"
#include "gui/styles/megatoy_style.hpp"
#include "gui/ui_context.hpp"
#include "gui/ui_scale.hpp"
#include "gui/window_title.hpp"
#include "imgui_internal.h"
#include "named_slider.hpp"
#include "patch_selector.hpp"
#include "patches/patch_lab.hpp"
#include "patches/patch_lab_sources.hpp"
#include "platform/system_text.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <imgui.h>
#include <optional>
#include <utility>
#include <vector>

namespace ui {
namespace {

const std::vector<EntryDisplay> &
current_entries(PatchLabState &state,
                const patches::PatchRepository &repository) {
  if (state.entries_revision != repository.revision()) {
    state.entries = build_entry_list(repository);
    state.entries_revision = repository.revision();
  }
  return state.entries;
}

/// A row of the source list: the icon, then the label. Drawn only where it
/// shows, as the list holds every patch.
bool icon_selectable(std::string_view icon, const std::string &label,
                     bool selected) {
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const float icon_width = ImGui::GetFontSize() * 1.25f;
  const bool clicked = ImGui::Selectable("##row", selected);
  if (!ImGui::IsItemVisible()) {
    return clicked;
  }
  const float line = ImGui::GetTextLineHeight();
  draw_instrument_icon(icon, pos, ImVec2(pos.x + icon_width, pos.y + line));
  ImGui::GetWindowDrawList()->AddText(
      ImVec2(pos.x + icon_width + ImGui::GetStyle().ItemInnerSpacing.x, pos.y),
      ImGui::GetColorU32(ImGuiCol_Text), label.c_str());
  return clicked;
}

/// What a source is called and its icon.
struct SourceLook {
  std::string name;
  std::string icon;
};

/// None when the source's entry has gone.
std::optional<SourceLook> source_look(const patches::PatchSession &session,
                                      const PatchLabSource &source) {
  if (source.patch) {
    return SourceLook{source.label, source.icon};
  }
  const auto *entry = session.find_entry(source.entry_path);
  if (entry == nullptr) {
    return std::nullopt;
  }
  return SourceLook{entry->name.empty()
                        ? display_preset_path(session.repository().display_path(
                              entry->relative_path))
                        : entry->name,
                    std::string(patches::icon_of(entry))};
}

/// None when the source's entry has gone or cannot be read.
std::optional<ym2612::Patch> source_patch(const patches::PatchSession &session,
                                          const PatchLabSource &source) {
  if (source.patch) {
    return source.patch;
  }
  const auto *entry = session.find_entry(source.entry_path);
  ym2612::Patch patch;
  if (entry == nullptr || !session.repository().load_patch(*entry, patch)) {
    return std::nullopt;
  }
  return patch;
}

/// The list a source slot opens: the open documents first, then every patch
/// in the browser.
bool render_source_list(const patches::PatchSession &session,
                        const std::vector<EntryDisplay> &entries,
                        PatchLabSource &source, char (&filter)[256]) {
  // -FLT_MIN, not -1.0f: a negative width is relative to what is available,
  // so -1.0f makes this the widest content by one pixel less each frame.
  ImGui::SetNextItemWidth(-FLT_MIN);
  ImGui::InputTextWithHint("##filter",
                           ICON_MEGATOY_MAGNIFYING_GLASS " Search...", filter,
                           sizeof(filter));
  if (ImGui::IsWindowAppearing()) {
    ImGui::SetKeyboardFocusHere(-1);
  }

  bool changed = false;
  ImGui::SetNextWindowSizeConstraints(ImVec2(0.0f, 0.0f),
                                      ImVec2(FLT_MAX, list_popup_height(16)));
  // Spaced like list rows, a combo's list as any other.
  ImGui::PushStyleVarY(ImGuiStyleVar_ItemSpacing, list_row_spacing());
  if (ImGui::BeginChild("##sources", ImVec2(0.0f, 0.0f),
                        ImGuiChildFlags_AutoResizeY)) {
    const auto sources = patch_lab_sources(session, entries, filter);
    for (const auto &item : sources) {
      if (item.kind == SourceRowKind::Heading) {
        ImGui::SeparatorText(item.text().c_str());
        continue;
      }
      if (item.kind == SourceRowKind::Document) {
        ImGui::PushID(static_cast<int>(item.document->id()));
        const std::string_view icon =
            patches::icon_of(session.document_entry(*item.document));
        if (icon_selectable(icon, item.label, false)) {
          source = {.patch = item.document->patch(),
                    .label = item.label,
                    .icon = std::string(icon)};
          changed = true;
        }
        ImGui::PopID();
        continue;
      }
      const auto &entry = *item.entry->entry;
      const bool selected = source.entry_path == entry.relative_path;
      ImGui::PushID(entry.relative_path.c_str());
      const bool clicked =
          icon_selectable(patches::icon_of(&entry), item.text(), selected);
      ImGui::PopID();
      if (clicked) {
        source = {.entry_path = entry.relative_path};
        changed = true;
      }
      if (selected && ImGui::IsWindowAppearing()) {
        ImGui::SetScrollHereY();
      }
    }
  }
  ImGui::EndChild();
  ImGui::PopStyleVar();
  return changed;
}

/// How much larger than the text Patch Lab's large buttons, Generate and the
/// Mix sources, draw their icons.
constexpr float kLargeButtonIconScale = 1.5f;

/// How tall Patch Lab's large buttons stand.
float large_button_height() { return ImGui::GetFrameHeight() * 2.0f; }

/// Where an icon `icon_width` wide, a gap and a name `name_width` wide start
/// so the three stand centred between `left` and `right`.
float centred_start(float left, float right, float icon_width,
                    float name_width) {
  const float gap = ImGui::GetStyle().ItemInnerSpacing.x * 2.0f;
  return std::round((left + right - (icon_width + gap + name_width)) * 0.5f);
}

/// A slot for one source: a click lists what it can take, and a patch
/// dragged from the browser drops into it.
void render_source_slot(const char *id, AppContext &ctx,
                        const std::vector<EntryDisplay> &entries,
                        PatchLabSource &source, char (&filter)[256],
                        float width) {
  const patches::PatchSession &session = ctx.services.patch_session;
  auto look = source_look(session, source);
  if (!look) {
    source = {};
    look.emplace();
  }

  ImGui::PushID(id);
  const ImGuiStyle &style = ImGui::GetStyle();
  const ImVec2 size(width, large_button_height());
  const bool clicked = ImGui::InvisibleButton("##slot", size);
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const bool hovered = ImGui::IsItemHovered();
  const bool held = ImGui::IsItemActive();

  if (ImGui::BeginDragDropTarget()) {
    const ImGuiPayload *payload = ImGui::GetDragDropPayload();
    if (payload != nullptr && payload->IsDataType(kPatchEntryPayload)) {
      const std::string path(static_cast<const char *>(payload->Data),
                             static_cast<std::size_t>(payload->DataSize));
      if (session.find_entry(path) != nullptr &&
          ImGui::AcceptDragDropPayload(kPatchEntryPayload) != nullptr) {
        source = {.entry_path = path};
      }
    } else if (payload != nullptr &&
               payload->IsDataType(os_file_drop::kPayload) &&
               ImGui::AcceptDragDropPayload(os_file_drop::kPayload) !=
                   nullptr) {
      // A file from outside: its patch as it is now, the first file of
      // several.
      if (const auto files = os_file_drop::take(); !files.empty()) {
        app::handle_drop_into(
            ctx, files.front(),
            [&source](const ym2612::Patch &patch,
                      const std::filesystem::path &path) {
              source = {.patch = patch,
                        .label = platform::composed(patch.name.empty()
                                                        ? path.stem().string()
                                                        : patch.name)};
            });
      }
    }
    ImGui::EndDragDropTarget();
  }

  const ImGuiID popup_id = ImGui::GetID("##source_list");
  if (clicked) {
    filter[0] = '\0';
    ImGui::OpenPopupEx(popup_id);
  }
  const bool open = ImGui::IsPopupOpen(popup_id, ImGuiPopupFlags_None);

  // A frame, as the editor's diagrams are, filled only under the pointer.
  auto *draw_list = ImGui::GetWindowDrawList();
  if (held || open || hovered) {
    draw_list->AddRectFilled(min, max,
                             ImGui::GetColorU32(held
                                                    ? ImGuiCol_FrameBgActive
                                                    : ImGuiCol_FrameBgHovered));
  }
  draw_list->AddRect(min, max,
                     styles::color_u32(styles::MegatoyCol::PreviewBorder));

  // The icon, as large as Generate's, and the name beside it, centred.
  const float icon_width =
      std::round(ImGui::GetFontSize() * kLargeButtonIconScale);
  if (source.empty()) {
    draw_centred_glyph(ICON_MEGATOY_PLUS, min, max,
                       ImGui::GetColorU32(ImGuiCol_TextDisabled),
                       kLargeButtonIconScale);
  } else {
    const float gap = style.ItemInnerSpacing.x * 2.0f;
    const float room =
        std::max(width - style.FramePadding.x * 2.0f - icon_width - gap, 0.0f);
    const float name_width =
        std::min(ImGui::CalcTextSize(look->name.c_str()).x, room);
    const float left = centred_start(min.x, max.x, icon_width, name_width);
    draw_instrument_icon(look->icon, ImVec2(left, min.y),
                         ImVec2(left + icon_width, max.y),
                         kLargeButtonIconScale);
    const float text_x = left + icon_width + gap;
    const float top =
        std::round((min.y + max.y - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::RenderTextEllipsis(
        draw_list, ImVec2(text_x, top), ImVec2(text_x + name_width, max.y),
        text_x + name_width, look->name.c_str(), nullptr, nullptr);
  }
  if (hovered) {
    ImGui::SetTooltip("%s", source.empty() ? "Choose a patch, or drop one here"
                                           : look->name.c_str());
  }

  // Laid out as a combo's list, which opens above when there is no room
  // below. A fixed width keeps the list from narrowing while it is filtered.
  const float list_width =
      std::min(std::max(width, ui::scale::px(320.0f)),
               ImGui::GetMainViewport()->WorkSize.x * 0.6f);
  ImGui::SetNextWindowSizeConstraints(ImVec2(list_width, 0.0f),
                                      ImVec2(list_width, FLT_MAX));
  if (ImGui::BeginComboPopup(popup_id, ImRect(min, max),
                             ImGuiComboFlags_None)) {
    if (render_source_list(session, entries, source, filter)) {
      filter[0] = '\0';
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndCombo();
  }
  ImGui::PopID();
}

/// The two patches, side by side.
void render_source_slots(AppContext &ctx, PatchLabState &state,
                         const std::vector<EntryDisplay> &entries) {
  const float spacing = ImGui::GetStyle().ItemSpacing.x;
  const float width = (ImGui::GetContentRegionAvail().x - spacing) * 0.5f;
  render_source_slot("a", ctx, entries, state.mix.source_a, state.picker_filter,
                     width);
  ImGui::SameLine();
  render_source_slot("b", ctx, entries, state.mix.source_b, state.picker_filter,
                     width);
}

void apply_patch_result(AppContext &ctx, const std::string &history_label,
                        const std::string &history_key,
                        const ym2612::Patch &new_patch) {
  app::begin_change(ctx, history_label, history_key);
  ctx.services.patch_session.show_untitled(new_patch);
  app::commit_change(ctx);
}

/**
 * Keeps a result with the settings it was made with, at the front of the
 * list, as the chosen one. A patch the list already holds moves there rather
 * than being listed twice.
 */
void remember_result(PatchLabState &state, PatchLabState::Page page,
                     std::string settings, const ym2612::Patch &patch) {
  const auto now = std::chrono::system_clock::now();
  const std::time_t now_time = std::chrono::system_clock::to_time_t(now);
  std::tm local_time{};
#if defined(_WIN32)
  localtime_s(&local_time, &now_time);
#else
  localtime_r(&now_time, &local_time);
#endif
  char time_text[9]{};
  std::strftime(time_text, sizeof(time_text), "%H:%M:%S", &local_time);

  const auto hash = patch.hash();
  std::erase_if(state.results, [&](const auto &result) {
    return result.patch.hash() == hash;
  });
  PatchLabState::SessionResult result{.id = state.next_result_id++,
                                      .page = page,
                                      .settings = std::move(settings),
                                      .created_at = time_text,
                                      .patch = patch,
                                      .mutate = state.mutate,
                                      .mix = state.mix};
  state.chosen_result = result.id;
  state.results.insert(state.results.begin(), std::move(result));
}

/// A page's Generate button: twice a button's height across the page, its
/// icon larger and its name beside it, the two centred.
bool generate_button() {
  const bool clicked =
      ImGui::Button("##generate", ImVec2(-FLT_MIN, large_button_height()));
  const ImVec2 min = ImGui::GetItemRectMin();
  const ImVec2 max = ImGui::GetItemRectMax();
  const char *label = "Generate";
  const ImVec2 label_size = ImGui::CalcTextSize(label);
  const float icon_width =
      std::round(ImGui::GetFontSize() * kLargeButtonIconScale);
  const float left = centred_start(min.x, max.x, icon_width, label_size.x);
  const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
  draw_centred_glyph(ICON_MEGATOY_REFRESH, ImVec2(left, min.y),
                     ImVec2(left + icon_width, max.y), color,
                     kLargeButtonIconScale);
  ImGui::GetWindowDrawList()->AddText(
      ImVec2(left + icon_width + ImGui::GetStyle().ItemInnerSpacing.x * 2.0f,
             std::round((min.y + max.y - label_size.y) * 0.5f)),
      color, label);
  return clicked;
}

/// A share as a whole percentage.
int percent(float share) {
  return static_cast<int>(std::lround(share * 100.0f));
}

/// A slider over 0 to 1 shown in whole percent, its name inside it.
bool named_percent_slider(const char *label, float &share) {
  int value = percent(share);
  if (!named_slider_int(label, &value, 0, 100, "%d%%")) {
    return false;
  }
  share = static_cast<float>(value) / 100.0f;
  return true;
}

void render_random_section(AppContext &ctx, PatchLabState &state) {
  ImGui::TextWrapped("Makes a new patch from scratch.");
  ImGui::Spacing();

  if (generate_button()) {
    auto result = patch_lab::random_patch({.mutate_iterations = 4});
    const auto key = "patch_lab.random: " + std::to_string(result.seed);
    remember_result(state, PatchLabState::Page::Random, {}, result.patch);
    apply_patch_result(ctx, "Patch Lab Random", key, result.patch);
  }
}

void render_mutate_section(AppContext &ctx, PatchLabState &state) {
  ImGui::TextWrapped("Varies the current patch at random.");
  ImGui::Spacing();

  state.mutate.amount = std::clamp(state.mutate.amount, 0, 12);
  state.mutate.probability = std::clamp(state.mutate.probability, 0.0f, 1.0f);

  ImGui::PushItemWidth(-FLT_MIN);
  named_slider_int("Variation Depth", &state.mutate.amount, 0, 12);
  named_percent_slider("Probability", state.mutate.probability);
  ImGui::PopItemWidth();
  ImGui::Checkbox("Allow algorithm change",
                  &state.mutate.allow_algorithm_variation);

  if (generate_button()) {
    auto before = ctx.services.patch_session.current_patch();
    patch_lab::mutate_in_place(before, state.mutate);
    remember_result(state, PatchLabState::Page::Mutate,
                    "Depth " + std::to_string(state.mutate.amount) + ", " +
                        std::to_string(percent(state.mutate.probability)) + "%",
                    before);
    apply_patch_result(ctx, "Patch Lab Mutate", before.hash(), before);
  }
}

/// A radio button with a line under it saying what it does.
bool described_radio(const char *label, bool active, const char *description) {
  const bool clicked = ImGui::RadioButton(label, active);
  ImGui::Indent(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x);
  ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted), "%s",
                     description);
  ImGui::Unindent(ImGui::GetFrameHeight() +
                  ImGui::GetStyle().ItemInnerSpacing.x);
  return clicked;
}

void render_mix_section(AppContext &ctx, PatchLabState &state,
                        const std::vector<EntryDisplay> &entries) {
  ImGui::TextWrapped("Makes a patch from two others.");
  ImGui::Spacing();

  render_source_slots(ctx, state, entries);
  ImGui::Spacing();

  using MixMode = PatchLabState::MixMode;
  if (described_radio("Pick", state.mix.mode == MixMode::Pick,
                      "Each parameter from A or B, at random")) {
    state.mix.mode = MixMode::Pick;
  }
  if (described_radio("Blend", state.mix.mode == MixMode::Blend,
                      "In between A and B")) {
    state.mix.mode = MixMode::Blend;
  }
  if (state.mix.mode == MixMode::Blend) {
    const float indent =
        ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x;
    ImGui::Indent(indent);
    // Its own id: the radio button above is "Blend" too.
    ImGui::SetNextItemWidth(-FLT_MIN);
    named_percent_slider("Blend##amount", state.mix.blend.mix);
    ImGui::Checkbox("Interpolate algorithm",
                    &state.mix.blend.interpolate_algorithm);
    ImGui::Unindent(indent);
  }

  ImGui::BeginDisabled(state.mix.source_a.empty() ||
                       state.mix.source_b.empty());
  if (generate_button()) {
    const auto a = source_patch(ctx.services.patch_session, state.mix.source_a);
    const auto b = source_patch(ctx.services.patch_session, state.mix.source_b);
    state.mix_failed = !a || !b;
    if (a && b) {
      const bool pick = state.mix.mode == MixMode::Pick;
      const auto patch = (pick ? patch_lab::merge(*a, *b)
                               : patch_lab::morph(*a, *b, state.mix.blend))
                             .patch;
      remember_result(
          state, PatchLabState::Page::Mix,
          pick ? "Pick"
               : "Blend " + std::to_string(percent(state.mix.blend.mix)) + "%",
          patch);
      apply_patch_result(ctx, "Patch Lab Mix", patch.hash(), patch);
    }
  }
  ImGui::EndDisabled();

  if (state.mix_failed) {
    ImGui::TextColored(styles::color(styles::MegatoyCol::TextMuted),
                       "Failed to load one or both patches.");
  }
}

/// The pages' names and icons, in the order the list shows them.
constexpr const char *kPageIcons[] = {ICON_MEGATOY_DICE, ICON_MEGATOY_VIRUS,
                                      ICON_MEGATOY_SHUFFLE};
constexpr const char *kPageNames[] = {"Random", "Mutate", "Mix"};

/// Puts back the page and settings `result` was made with, and its patch.
void choose_result(AppContext &ctx, PatchLabState &state,
                   const PatchLabState::SessionResult &result) {
  state.page = result.page;
  state.chosen_result = result.id;
  if (result.page == PatchLabState::Page::Mutate) {
    state.mutate = result.mutate;
  } else if (result.page == PatchLabState::Page::Mix) {
    state.mix = result.mix;
  }
  apply_patch_result(ctx, "Apply Patch Lab Result",
                     "patch_lab.result:" + std::to_string(result.id),
                     result.patch);
}

/// How wide the list down the left is: room for a page's name, and for a
/// result's settings at their longest.
float lab_list_width() {
  const ImGuiStyle &style = ImGui::GetStyle();
  float text = ImGui::CalcTextSize("Depth 12, 100%").x;
  for (std::size_t i = 0; i < std::size(kPageNames); ++i) {
    text = std::max(text, ImGui::CalcTextSize(kPageNames[i]).x);
  }
  return ImGui::GetFontSize() + style.ItemInnerSpacing.x + text +
         style.FramePadding.x * 2.0f + style.WindowPadding.x * 2.0f;
}

/// A row of the list: the icon, muted where `muted_icon`, then a line of
/// text, and under it a second one, muted, when there is one.
bool lab_list_row(const char *icon, bool muted_icon, const char *text,
                  const char *muted_text, bool selected) {
  const ImGuiStyle &style = ImGui::GetStyle();
  const float line = ImGui::GetTextLineHeight();
  const float gap = ui::scale::px(2.0f);
  const ImVec2 row = ImGui::GetCursorScreenPos();
  const bool two_lines = text != nullptr && muted_text != nullptr;
  const bool clicked = ImGui::Selectable(
      "##row", selected, 0, ImVec2(0.0f, two_lines ? line * 2.0f + gap : line));
  ImDrawList *draw_list = ImGui::GetWindowDrawList();
  const float inset = style.FramePadding.x;
  const ImU32 text_color = ImGui::GetColorU32(ImGuiCol_Text);
  const ImU32 muted_color = styles::color_u32(styles::MegatoyCol::TextMuted);
  draw_list->AddText(ImVec2(row.x + inset, row.y),
                     muted_icon ? muted_color : text_color, icon);
  const float text_x =
      row.x + inset + ImGui::GetFontSize() + style.ItemInnerSpacing.x;
  if (text != nullptr) {
    draw_list->AddText(ImVec2(text_x, row.y), text_color, text);
  }
  if (muted_text != nullptr) {
    draw_list->AddText(ImVec2(text_x, two_lines ? row.y + line + gap : row.y),
                       muted_color, muted_text);
  }
  return clicked;
}

/// The pages down the left, and under them the results made on them, each
/// with its page's icon, what it was made with and when; choosing one puts
/// back its page and settings.
void render_lab_list(AppContext &ctx, PatchLabState &state) {
  if (begin_side_list("##patch_lab_list", lab_list_width())) {
    begin_side_list_rows();
    // The pages and the results each in their own ID scope: a result's id
    // can be a page's index.
    ImGui::PushID("pages");
    for (std::size_t i = 0; i < std::size(kPageNames); ++i) {
      const auto page = static_cast<PatchLabState::Page>(i);
      ImGui::PushID(static_cast<int>(i));
      if (lab_list_row(kPageIcons[i], false, kPageNames[i], nullptr,
                       state.page == page && !state.chosen_result)) {
        state.page = page;
        state.chosen_result.reset();
      }
      ImGui::PopID();
    }
    ImGui::PopID();
    end_side_list_rows();

    ImGui::SeparatorText("Results");
    begin_side_list_rows();
    if (state.results.empty()) {
      ImGui::PushStyleColor(ImGuiCol_Text,
                            styles::color(styles::MegatoyCol::TextMuted));
      ImGui::TextWrapped("Generated patches appear here.");
      ImGui::PopStyleColor();
    }
    const PatchLabState::SessionResult *chosen = nullptr;
    ImGui::PushID("results");
    for (const auto &result : state.results) {
      ImGui::PushID(static_cast<int>(result.id));
      const bool has_settings = !result.settings.empty();
      // A result's icon is muted, so it stands apart from the pages'.
      if (lab_list_row(kPageIcons[static_cast<std::size_t>(result.page)], true,
                       has_settings ? result.settings.c_str() : nullptr,
                       result.created_at.c_str(),
                       state.chosen_result == result.id)) {
        chosen = &result;
      }
      ImGui::PopID();
    }
    ImGui::PopID();
    end_side_list_rows();
    if (chosen != nullptr) {
      choose_result(ctx, state, *chosen);
    }
  }
  end_side_list();
}

} // namespace

void render_patch_lab(const char *title, UiContext &ctx) {
  if (!ctx.state.prefs.show_patch_lab) {
    return;
  }
  auto &state = ctx.view.patch_lab;

  ImGui::SetNextWindowSize(ui::scale::px(ImVec2(700, 320)),
                           ImGuiCond_FirstUseEver);

  areas::keep_in_area(areas::Area::FooterRight, title,
                      ImGuiDockNodeFlags_NoTabBar);
  if (!ui::begin_window(title, nullptr)) {
    ImGui::End();
    return;
  }

  render_lab_list(ctx, state);
  // One child per page, so each keeps its own scroll.
  ImGui::PushID(static_cast<int>(state.page));
  if (ImGui::BeginChild("##PatchLabControls", ImVec2(0, 0), false)) {
    switch (state.page) {
    case PatchLabState::Page::Random:
      render_random_section(ctx, state);
      break;
    case PatchLabState::Page::Mutate:
      render_mutate_section(ctx, state);
      break;
    case PatchLabState::Page::Mix:
      render_mix_section(
          ctx, state,
          current_entries(state, ctx.services.patch_session.repository()));
      break;
    }
  }
  ImGui::EndChild();
  ImGui::PopID();

  ImGui::End();
}

} // namespace ui
