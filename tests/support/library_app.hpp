#pragma once

#include "core/status.hpp"
#include "formats/ginpkg.hpp"
#include "formats/patch_loader.hpp"
#include "patch_actions.hpp"
#include "support/app.hpp"
#include "support/fake_desktop.hpp"
#include "support/files.hpp"
#include "support/library.hpp"
#include "support/patches.hpp"
#include "support/test.hpp"

#include <algorithm>
#include <filesystem>
#include <initializer_list>
#include <set>
#include <source_location>
#include <string>
#include <vector>

/// The app as launched with one workspace folder, "patches". A test makes a
/// request, answers what it asks and compares text() with what it expects.
/// Paths are given and shown from `root`.
struct LibraryApp : App {
  std::filesystem::path folder = root / "patches";
  patches::PatchSession &session = services.patch_session;
  patches::PatchRepository &repository = session.repository();
  UIState &ui = state.ui_state();

  LibraryApp() {
    megatoy::status::clear();
    fake_desktop = {};
    fake_desktop.bin = root / "bin";
    // Some builds have presets beside the executable; here there are none.
    const_cast<megatoy::system::DirectoryPaths &>(services.path_service.paths())
        .builtin_presets_root = root / "presets";
    services.preference_manager.set_show_builtin_presets(false);
    add_workspace_folder(folder);
    session.initialize_patch_defaults();
  }
  ~LibraryApp() { megatoy::status::clear(); }

  void add_workspace_folder(const std::filesystem::path &path) {
    std::filesystem::create_directories(path);
    CHECK(services.preference_manager.add_workspace_folder(path));
    session.sync_workspace();
  }

  /// Adds a patch, or a version to a package, that `algorithm` tells apart.
  void add(const std::string &path, int algorithm) {
    auto patch = make_patch(algorithm);
    patch.name = std::filesystem::path(path).stem().string();
    std::filesystem::create_directories((root / path).parent_path());
    CHECK(patches::write_patch(patch, root / path));
    repository.refresh();
  }

  /// Adds a bank with one instrument, "v<algorithm>", for each algorithm.
  void add_bank(const std::string &path,
                std::initializer_list<int> algorithms) {
    std::string text = "//MiOPMdrv\n";
    int index = 0;
    for (const int algorithm : algorithms) {
      const auto number = std::to_string(algorithm);
      text += "@:" + std::to_string(index++) + " v" + number + "\nCH: 64 0 " +
              number + " 0 0 120 0\n";
      for (const char *op : {"M1", "C1", "M2", "C2"}) {
        text += op + std::string(": 31 0 0 5 2 0 0 15 3 0 0\n");
      }
    }
    write_bytes(root / path, {text.begin(), text.end()});
    repository.refresh();
  }

  void rate(const std::string &path, int stars) {
    CHECK(session.set_entry_rating(entry(path), stars));
  }

  /// A folder with a bank, a package that is open, and a rated patch that is
  /// open with unsaved changes.
  void add_pads() {
    add_bank("patches/pads/bank.opm", {1, 2});
    add("patches/pads/pack.ginpkg", 5);
    add("patches/pads/pack.ginpkg", 6);
    add("patches/pads/warm.dmp", 4);
    rate("patches/pads/warm.dmp", 2);
    open("patches/pads/pack.ginpkg/latest");
    open("patches/pads/warm.dmp");
    edit(7);
  }

  /// What the Library lists at `path`: a file, a folder or, below a bank or a
  /// package, one of its patches.
  patches::PatchEntry entry(const std::string &path) const {
    if (const auto *listed = repository.find_by_full_path(root / path)) {
      return *listed;
    }
    const auto *inside = repository.find_entry(path);
    CHECK(inside != nullptr);
    return *inside;
  }

  patches::DocumentId open(const std::string &path) {
    CHECK(patch_actions::open_entry(context, entry(path), /*pinned=*/true));
    return session.active_document_id();
  }

  /// Changes the active document, as one undo step.
  void edit(int algorithm) {
    patch_actions::begin_change(context, "Algorithm", {});
    session.current_patch().instrument.algorithm =
        static_cast<std::uint8_t>(algorithm);
    patch_actions::commit_change(context);
  }

  /// The dialog waiting for an answer: its words and its confirming button.
  std::string question() const {
    if (const auto &danger = ui.danger_confirmation_state; danger.requested) {
      return danger.title + "\n" + danger.message + "\n[" +
             danger.confirm_label + "]";
    }
    if (const auto &prompt = ui.text_prompt_state; prompt.requested) {
      return prompt.title + "\n" + prompt.label + ": " + prompt.buffer + "\n[" +
             prompt.confirm_label + "]";
    }
    if (const auto &unsaved = ui.confirmation_state;
        unsaved.show_unsaved_changes_dialog) {
      return unsaved.dialog_message +
             (patches::confirmation_offers_save(unsaved) ? "\n[Save]" : "");
    }
    return {};
  }

  void confirm() {
    auto &danger = ui.danger_confirmation_state;
    CHECK(danger.requested);
    const auto confirmed = danger.on_confirm;
    danger.clear();
    confirmed();
  }

  /// Why the prompt does not take `name`; empty when it does.
  std::string refusal(const std::string &name) const {
    return ui.text_prompt_state.validator(name);
  }

  void answer(const std::string &name) {
    auto &prompt = ui.text_prompt_state;
    CHECK(prompt.requested);
    CHECK(refusal(name) == "");
    const auto confirmed = prompt.on_confirm;
    prompt.clear();
    confirmed(name);
  }

  /// The words of the last toast.
  std::string toast() const {
    const auto toasts = megatoy::status::entries();
    return toasts.empty() ? "" : toasts.back().message;
  }

  /// Presses the button on the last toast.
  void press(const std::string &label) {
    const auto toasts = megatoy::status::entries();
    CHECK(!toasts.empty());
    CHECK(toasts.back().action.label == label);
    megatoy::status::dismiss(toasts.back().id);
    toasts.back().action.perform();
  }

  /// A failure names the line of the test that expected something else.
  void expect(const std::string &expected,
              std::source_location from = std::source_location::current()) {
    DOCTEST_INFO("line ", from.line());
    CHECK(text() == expected);
  }

  /// Presses Undo, which puts everything back as it was `before`.
  void check_undo(const std::string &before, const std::string &toast,
                  std::source_location from = std::source_location::current()) {
    press("Undo");
    expect(before + toast + "\n", from);
  }

  /**
   * One line for each file, open document and toast, after an empty one. A
   * file or a document is told by its algorithm, a package by those of its
   * versions, and a sidecar by its rating; a document outside the workspace
   * by a path that starts with "/". The Library has to list what is there.
   */
  std::string text() {
    const auto listed = listing(repository.tree());
    repository.refresh();
    CHECK(listed == listing(repository.tree()));

    std::set<std::string> files;
    const std::filesystem::path &top = root;
    for (const auto &item :
         std::filesystem::recursive_directory_iterator(top)) {
      const auto path = shown(item.path());
      if (path.starts_with("home")) {
        continue;
      }
      if (!item.is_directory()) {
        files.insert(path + contents(item.path()) + "\n");
      } else if (std::filesystem::is_empty(item.path())) {
        files.insert(path + "/\n");
      }
    }
    std::string text = "\n";
    for (const auto &file : files) {
      text += file;
    }
    for (const auto &document : session.documents()) {
      const bool active = document->id() == session.active_document_id();
      const std::filesystem::path path = document->selection_path();
      text += (active ? "active \"" : "open \"") +
              patches::document_label(*document) + "\"" +
              algorithm_of(document->patch()) +
              (document->is_modified() ? " modified" : "") +
              (path.empty() ? "" : " ") +
              (path.is_absolute() ? "/" + shown(path) : path.generic_string()) +
              "\n";
    }
    for (const auto &toast : megatoy::status::entries()) {
      constexpr const char *kSeverities[] = {"info", "success", "warning",
                                             "error"};
      text += std::string(kSeverities[static_cast<int>(toast.severity)]) +
              ": " + without_root(toast.message) +
              (toast.action.valid() ? " [" + toast.action.label + "]" : "") +
              "\n";
    }
    return text;
  }

private:
  std::string shown(const std::filesystem::path &path) const {
    return path.lexically_relative(root).generic_string();
  }

  std::string without_root(std::string message) const {
    std::replace(message.begin(), message.end(), '\\', '/');
    const auto head = (root / "").generic_string();
    if (const auto at = message.find(head); at != std::string::npos) {
      message.erase(at, head.size());
    }
    return message;
  }

  static std::string algorithm_of(const ym2612::Patch &patch) {
    return " " + std::to_string(patch.instrument.algorithm);
  }

  static std::string contents(const std::filesystem::path &file) {
    if (file.extension() == ".json") {
      return " rated " +
             std::to_string(read_json(file).value("star_rating", 0));
    }
    std::string text;
    if (file.extension() == ".ginpkg") {
      const auto package = formats::ginpkg::load_package(file).value();
      for (const auto &version : package.history()) {
        text += algorithm_of(
            formats::ginpkg::read_version(package, version.uuid).value());
      }
    }
    for (const auto &patch : formats::load_patch_from_file(file).patches) {
      text += algorithm_of(patch);
    }
    return text.empty() ? " " + read_text(file) : text;
  }

  /// What the Library lists, with the ratings it shows.
  static std::string listing(const std::vector<patches::PatchEntry> &entries) {
    std::string text;
    for (const auto &entry : entries) {
      text += entry.relative_path + " " +
              std::to_string(entry.metadata ? entry.metadata->star_rating : 0) +
              "\n" + listing(entry.children);
    }
    return text;
  }
};
