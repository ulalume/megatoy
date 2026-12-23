#include "platform/host.hpp"

#include "audio/audio_transport.hpp"
#include "formats/patch_url.hpp"
#include "platform/web/js_string.hpp"
#include "platform/web/local_storage.hpp"
#include "platform/web/web_keyboard_layout.hpp"
#include "platform/web/web_midi_backend.hpp"
#include "platform/web/web_storage.hpp"
#include "platform/web/web_storage_bootstrap.hpp"

#include <emscripten.h>
#include <utility>

namespace platform::host {

EM_JS_DEPS(megatoy_host, "$stringToNewUTF8");

// clang-format off
EM_JS(char *, megatoy_page_query, (), {
  return stringToNewUTF8(location.search);
});

EM_JS(void, megatoy_set_page_query, (const char *query), {
  history.replaceState(null, "",
                       location.pathname + UTF8ToString(query) + location.hash);
});
// clang-format on

namespace {

constexpr const char *kSettingsKey = "megatoy_preferences";

/// The query of the page's address.
std::string &page_query() {
  static std::string query =
      web::take_js_string(megatoy_page_query()).value_or("");
  return query;
}

} // namespace

std::unique_ptr<AudioTransport> make_audio_transport() { return nullptr; }

std::unique_ptr<MidiBackend> make_midi_backend() {
  return web::make_midi_backend();
}

void files_written() { web::request_storage_persist(); }

std::optional<ym2612::Patch> shared_patch(const ym2612::Patch &defaults) {
  return formats::patch_url::parse_query(page_query(), defaults);
}

void current_patch_changed(const ym2612::Patch &patch) {
  auto query = formats::patch_url::build_query(patch);
  if (query != page_query()) {
    megatoy_set_page_query(query.c_str());
    page_query() = std::move(query);
  }
}

bool seed_workspace(megatoy::workspace::Workspace &workspace) {
  return web::bootstrap_workspace(workspace);
}

std::filesystem::path required_workspace_folder() {
  return web::default_workspace_folder();
}

bool keeps_settings() { return true; }

std::optional<std::string> read_settings() {
  return web::read_local_storage(kSettingsKey);
}

bool write_settings(const std::string &text) {
  return web::write_local_storage(kSettingsKey, text);
}

bool has_keyboard_layout() { return false; }

std::vector<LayoutKey> take_keyboard_layout() {
  return web::take_keyboard_layout();
}

} // namespace platform::host
