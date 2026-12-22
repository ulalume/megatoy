#pragma once

#include "platform/file_dialog.hpp"

#include <filesystem>
#include <functional>
#include <utility>

/// What the system's Trash and file dialogs do in the tests of the UI, which
/// are linked with stand-ins for them and for the browser.
struct FakeDesktop {
  enum class Trash { Works, Missing, Refuses, KeepsPlaceSecret };
  Trash trash = Trash::Works;
  /// Where what is deleted goes. The UI calls it the Bin.
  std::filesystem::path bin;

  /// How a dialog ends, and with which path.
  platform::file_dialog::DialogResult result =
      platform::file_dialog::DialogResult::Cancelled;
  std::filesystem::path chosen;
  /// The folder and the name a save dialog started with.
  std::filesystem::path offered;
  /// Run as a save dialog opens.
  std::function<void()> on_save_dialog;

  void choose(std::filesystem::path path) {
    result = platform::file_dialog::DialogResult::Ok;
    chosen = std::move(path);
  }
};

extern FakeDesktop fake_desktop;
