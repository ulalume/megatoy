#pragma once

#include "app_context.hpp"
#include "app_services.hpp"
#include "app_state.hpp"
#include "platform/platform_services.hpp"
#include "platform/std_file_system.hpp"
#include "support/silent_transport.hpp"
#include "support/temp_dir.hpp"
#include "support/test.hpp"

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>

/// AppServices reads its configuration from the home directory; point that
/// somewhere disposable for the test's lifetime.
class ScopedHome {
public:
  explicit ScopedHome(const std::filesystem::path &home)
#if defined(_WIN32)
      : variable_("USERPROFILE")
#else
      : variable_("HOME")
#endif
  {
    if (const char *previous = std::getenv(variable_.c_str())) {
      previous_ = previous;
    }
#if defined(_WIN32)
    CHECK(_putenv_s(variable_.c_str(), home.string().c_str()) == 0);
#else
    CHECK(setenv(variable_.c_str(), home.string().c_str(), 1) == 0);
#endif
  }

  ~ScopedHome() {
#if defined(_WIN32)
    _putenv_s(variable_.c_str(), previous_.value_or("").c_str());
#else
    if (previous_) {
      setenv(variable_.c_str(), previous_->c_str(), 1);
    } else {
      unsetenv(variable_.c_str());
    }
#endif
  }

private:
  std::string variable_;
  std::optional<std::string> previous_;
};

class TestPlatform final : public platform::PlatformServicesProvider {
public:
  platform::StdFileSystem &file_system() override { return file_system_; }
  std::unique_ptr<AudioTransport> create_audio_transport() override {
    auto created = std::make_unique<SilentTransport>();
    transport = created.get();
    return created;
  }
  std::unique_ptr<MidiBackend> create_midi_backend() override {
    return nullptr;
  }
  std::shared_ptr<update::ReleaseInfoProvider>
  release_info_provider() override {
    return nullptr;
  }

  /// The one the app plays through.
  SilentTransport *transport = nullptr;

private:
  platform::StdFileSystem file_system_;
};

/// The app's services, with a home of their own.
struct App {
  App() { std::filesystem::create_directories(root / "home"); }

  TempDir root;
  ScopedHome home{root / "home"};
  TestPlatform platform;
  AppServices services{platform};
  AppState state;
  AppContext context{services, state};
};
