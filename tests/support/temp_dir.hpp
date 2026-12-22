#pragma once

#include <filesystem>
#include <random>
#include <string>
#include <system_error>

/// An empty folder for one test case, gone with it. Its path is resolved, as
/// the ones the repository stores are.
class TempDir {
public:
  TempDir() {
    const auto temp =
        std::filesystem::canonical(std::filesystem::temp_directory_path());
    std::random_device random;
    do {
      path_ = temp / ("megatoy_test_" + std::to_string(random()));
    } while (!std::filesystem::create_directory(path_));
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }
  TempDir(const TempDir &) = delete;
  TempDir &operator=(const TempDir &) = delete;

  operator const std::filesystem::path &() const { return path_; }
  std::filesystem::path operator/(const std::filesystem::path &name) const {
    return path_ / name;
  }

private:
  std::filesystem::path path_;
};
