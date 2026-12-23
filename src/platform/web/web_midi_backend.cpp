#include "platform/web/web_midi_backend.hpp"

#include "platform/web/js_string.hpp"

#include <emscripten.h>
#include <sstream>
#include <utility>

namespace platform::web {

EM_JS_DEPS(megatoy_web_midi, "$stringToNewUTF8");

// clang-format off
EM_JS(bool, megatoy_web_midi_supported, (), {
  return typeof navigator.requestMIDIAccess === "function";
});

EM_JS(void, megatoy_web_midi_request, (int last_source), {
  navigator.requestMIDIAccess().then(function(access) {
    // Each input plays as a source of its own, numbered from 1; those past
    // the last number share it.
    var sources = new Map();
    function sourceOf(input) {
      if (!sources.has(input.id)) {
        var taken = Array.from(sources.values());
        var source = 1;
        while (source < last_source && taken.includes(source)) source++;
        sources.set(input.id, source);
      }
      return sources.get(input.id);
    }
    function listen() {
      var names = [];
      access.inputs.forEach(function(input) {
        names.push(input.name || input.id || "MIDI");
        input.onmidimessage = function(event) {
          var data = event.data;
          Module["_megatoy_web_midi_message"](sourceOf(input), data[0],
                                              data[1], data[2]);
        };
      });
      Module["_megatoy_web_midi_ports"](stringToNewUTF8(names.join("\n")));
    }
    access.onstatechange = function(event) {
      var id = event.port.id;
      if (event.port.state === "disconnected" && sources.has(id)) {
        // What it held is let go, and its number is free again.
        Module["_megatoy_web_midi_closed"](sources.get(id));
        sources.delete(id);
      }
      listen();
    };
    listen();
  }).catch(function(error) {
    Module["_megatoy_web_midi_failed"](
        stringToNewUTF8(error.message || "Failed to access WebMIDI."));
  });
});
// clang-format on

namespace {

class WebMidiBackend : public MidiBackend {
public:
  bool initialize() override { return true; }

  std::optional<std::vector<std::string>> poll() override {
    return std::exchange(ports_, std::nullopt);
  }

  StatusInfo status() const override { return status_; }

  void request_access() override {
    if (status_.show_enable_button) {
      status_ = {.message = "Requesting WebMIDI access…",
                 .enable_button_disabled = true};
      megatoy_web_midi_request(kLastSource);
    }
  }

  void set_ports(std::vector<std::string> names) {
    status_ = {.message = "WebMIDI enabled. Awaiting input…"};
    ports_ = std::move(names);
  }

  void fail(std::string reason) {
    status_ = {.message = std::move(reason), .show_enable_button = true};
  }

  using MidiBackend::emit;

private:
  StatusInfo status_ =
      megatoy_web_midi_supported()
          ? StatusInfo{.message = "WebMIDI requires permission. Click Enable "
                                  "WebMIDI.",
                       .show_enable_button = true}
          : StatusInfo{.message = "WebMIDI unsupported in this browser."};
  std::optional<std::vector<std::string>> ports_;
};

/// The one there is, for JavaScript to call.
WebMidiBackend *backend = nullptr;

} // namespace

extern "C" {

/// Bytes the message does not have are 0.
EMSCRIPTEN_KEEPALIVE void megatoy_web_midi_message(int source, int status,
                                                   int data1, int data2) {
  MidiMessage message;
  message.source = static_cast<std::uint8_t>(source);
  if (parse_midi_message(static_cast<std::uint8_t>(status),
                         static_cast<std::uint8_t>(data1),
                         static_cast<std::uint8_t>(data2), message)) {
    backend->emit(message);
  }
}

EMSCRIPTEN_KEEPALIVE void megatoy_web_midi_closed(int source) {
  backend->emit({.type = MidiMessage::Type::SourceClosed,
                 .source = static_cast<std::uint8_t>(source)});
}

/// The inputs' names, one a line.
EMSCRIPTEN_KEEPALIVE void megatoy_web_midi_ports(char *lines) {
  std::istringstream input(take_js_string(lines).value_or(""));
  std::vector<std::string> names;
  for (std::string name; std::getline(input, name);) {
    names.push_back(std::move(name));
  }
  backend->set_ports(std::move(names));
}

EMSCRIPTEN_KEEPALIVE void megatoy_web_midi_failed(char *reason) {
  backend->fail(take_js_string(reason).value_or(""));
}

} // extern "C"

std::unique_ptr<MidiBackend> make_midi_backend() {
  auto made = std::make_unique<WebMidiBackend>();
  backend = made.get();
  return made;
}

} // namespace platform::web
