#include "platform/file_dialog.hpp"

#include "core/utf8_utils.hpp"

#include <iostream>
#include <nfd.hpp>
#include <string>

namespace platform::file_dialog {

namespace {

bool initialized = false;

DialogResult failed(const char *what) {
  const char *error = NFD::GetError();
  std::cerr << what << ": " << (error != nullptr ? error : "unknown error")
            << std::endl;
  return DialogResult::Error;
}

DialogResult answer(nfdresult_t result, const NFD::UniquePathU8 &chosen,
                    std::filesystem::path &selected_path) {
  switch (result) {
  case NFD_OKAY:
    selected_path = megatoy::utf8::to_path(chosen.get());
    return DialogResult::Ok;
  case NFD_CANCEL:
    return DialogResult::Cancelled;
  default:
    return failed("Error in the file dialog");
  }
}

/// NFD takes null for none.
const char *or_null(const std::string &text) {
  return text.empty() ? nullptr : text.c_str();
}

} // namespace

bool initialize() {
  initialized = initialized || NFD::Init() == NFD_OKAY;
  if (!initialized) {
    failed("Failed to initialize Native File Dialog");
  }
  return initialized;
}

void shutdown() {
  if (initialized) {
    NFD::Quit();
    initialized = false;
  }
}

DialogResult pick_folder(const std::filesystem::path &default_path,
                         std::filesystem::path &selected_path) {
  if (!initialize()) {
    return DialogResult::Error;
  }
  NFD::UniquePathU8 chosen;
  const auto start = megatoy::utf8::from_path(default_path);
  const auto result = NFD::PickFolder(chosen, or_null(start));
  return answer(result, chosen, selected_path);
}

// macOS asks with a Format popup of its own: file_dialog_mac.mm.
#if !defined(__APPLE__)
DialogResult save_file(const std::filesystem::path &default_dir,
                       const std::string &stem,
                       const std::vector<FileFilter> &filters,
                       std::filesystem::path &selected_path) {
  if (!initialize()) {
    return DialogResult::Error;
  }
  std::vector<std::string> extensions;
  for (const auto &filter : filters) {
    auto &list = extensions.emplace_back();
    for (const auto &extension : filter.extensions) {
      list += (list.empty() ? "" : ",") + extension;
    }
  }
  std::vector<nfdu8filteritem_t> items;
  for (std::size_t i = 0; i < filters.size(); ++i) {
    items.push_back({filters[i].label.c_str(), extensions[i].c_str()});
  }

  NFD::UniquePathU8 chosen;
  const auto start = megatoy::utf8::from_path(default_dir);
#if defined(_WIN32)
  // Windows changes the extension with the format picked.
  const auto name = name_with_first_extension(stem, filters);
#else
  // GTK adds the picked format's extension to a name that has none.
  const auto &name = stem;
#endif
  const auto result = NFD::SaveDialog(
      chosen, items.data(), static_cast<nfdfiltersize_t>(items.size()),
      or_null(start), or_null(name));
  return answer(result, chosen, selected_path);
}
#endif

std::string name_with_first_extension(const std::string &stem,
                                      const std::vector<FileFilter> &filters) {
  return filters.empty() || filters.front().extensions.empty()
             ? stem
             : stem + "." + filters.front().extensions.front();
}

} // namespace platform::file_dialog
