#pragma once

#include "gui/components/menu_rows.hpp"
#include "gui/native_menu.hpp"

#include <cstddef>
#include <imgui.h>
#include <imgui_internal.h>
#include <optional>
#include <string>
#include <vector>

namespace ui {

/**
 * The rows of a menu, laid out by the same code whether ImGui draws the
 * menu or the system's menu bar shows it. A row returns true when chosen.
 */
class MenuBuilder {
public:
  virtual ~MenuBuilder() = default;
  /// A submenu, its rows up to end_menu() submitted only when it returns
  /// true.
  virtual bool begin_menu(const char *label, bool enabled = true) = 0;
  virtual void end_menu() = 0;
  /// A row with its shortcut shown beside it, ticked when `checked`, with
  /// `icon` in a column of its own where ImGui draws it.
  virtual bool item(const char *label, const char *shortcut = nullptr,
                    bool checked = false, bool enabled = true,
                    const char *icon = nullptr) = 0;
  virtual void separator() = 0;
  /// Says what the row just added needs while it is disabled.
  virtual void disabled_hint(const char *text) = 0;
};

/// The rows drawn by ImGui, in a menu or popup already begun.
class ImGuiMenuBuilder final : public MenuBuilder {
public:
  bool begin_menu(const char *label, bool enabled = true) override {
    return ui::begin_menu(label, enabled);
  }
  void end_menu() override { ui::end_menu(); }
  bool item(const char *label, const char *shortcut, bool checked,
            bool enabled, const char *icon) override {
    return ImGui::MenuItemEx(label, icon, shortcut, checked, enabled);
  }
  void separator() override { ImGui::Separator(); }
  void disabled_hint(const char *text) override {
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled) &&
        !ImGui::IsItemHovered()) {
      ImGui::SetTooltip("%s", text);
    }
  }
};

/**
 * The rows written down for the system's menu bar, or, given `chosen`, the
 * rows run again to act on the one picked there: only it returns true.
 */
class NativeMenuBuilder final : public MenuBuilder {
public:
  explicit NativeMenuBuilder(
      std::optional<native_menu::Path> chosen = std::nullopt)
      : chosen_(std::move(chosen)) {}

  bool begin_menu(const char *label, bool enabled = true) override {
    native_menu::Item menu;
    menu.label = label;
    menu.enabled = enabled;
    menu.is_menu = true;
    const bool on_path = chosen_ && is_on_chosen_path();
    level().push_back(std::move(menu));
    path_.push_back(level().size() - 1);
    const bool open = chosen_ ? on_path : enabled;
    if (!open) {
      path_.pop_back();
    }
    return open;
  }

  void end_menu() override { path_.pop_back(); }

  bool item(const char *label, const char *shortcut, bool checked,
            bool enabled, const char *) override {
    native_menu::Item row;
    row.label = label;
    row.shortcut = shortcut != nullptr ? shortcut : "";
    row.checked = checked;
    row.enabled = enabled;
    level().push_back(std::move(row));
    if (!chosen_ || !enabled) {
      return false;
    }
    path_.push_back(level().size() - 1);
    const bool picked = *chosen_ == path_;
    path_.pop_back();
    return picked;
  }

  void separator() override {
    native_menu::Item line;
    line.separator = true;
    level().push_back(std::move(line));
  }

  void disabled_hint(const char *text) override {
    if (!level().empty() && !level().back().enabled) {
      level().back().hint = text;
    }
  }

  /// The rows written down.
  std::vector<native_menu::Item> take() { return std::move(rows_); }

private:
  std::vector<native_menu::Item> &level() {
    std::vector<native_menu::Item> *rows = &rows_;
    for (const std::size_t index : path_) {
      rows = &(*rows)[index].children;
    }
    return *rows;
  }

  /// Whether the submenu about to be added leads to the chosen row.
  bool is_on_chosen_path() {
    const std::size_t index = level().size();
    if (chosen_->size() <= path_.size() + 1) {
      return false;
    }
    for (std::size_t i = 0; i < path_.size(); ++i) {
      if ((*chosen_)[i] != path_[i]) {
        return false;
      }
    }
    return (*chosen_)[path_.size()] == index;
  }

  std::optional<native_menu::Path> chosen_;
  std::vector<native_menu::Item> rows_;
  native_menu::Path path_;
};

} // namespace ui
