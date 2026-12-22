#pragma once

#include "support/test.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

/// Text files are read and written with the system's own line ends, as
/// megatoy writes its sidecars.
inline std::string read_text(const std::filesystem::path &path) {
  std::ifstream file(path);
  CHECK(file.good());
  return {std::istreambuf_iterator<char>(file), {}};
}

inline nlohmann::json read_json(const std::filesystem::path &path) {
  return nlohmann::json::parse(read_text(path));
}

/// Makes the folders above `path` too, as the writers below do.
inline void write_text(const std::filesystem::path &path,
                       const std::string &text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream file(path);
  file << text;
  CHECK(file.good());
}

inline void write_bytes(const std::filesystem::path &path,
                        const std::vector<std::uint8_t> &bytes) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream file(path, std::ios::binary);
  file.write(reinterpret_cast<const char *>(bytes.data()),
             static_cast<std::streamsize>(bytes.size()));
  CHECK(file.good());
}
