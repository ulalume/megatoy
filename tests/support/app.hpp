#pragma once

#include "app/context.hpp"
#include "app/services.hpp"
#include "app/state.hpp"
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

/// The app's services, with a home of their own.
struct App {
  App() { std::filesystem::create_directories(root / "home"); }

  TempDir root;
  ScopedHome home{root / "home"};
  /// Owned by `services`.
  SilentTransport *transport = new SilentTransport;
  AppServices services{std::unique_ptr<AudioTransport>(transport)};
  AppState state;
  AppContext context{services, state};
};
