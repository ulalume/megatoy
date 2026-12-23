#pragma once

#include "support/test.hpp"

#include <filesystem>
#include <miniz.h>
#include <string>
#include <utility>
#include <vector>

/// The name and text of each file in a .ginpkg, in its order.
using PackageFiles = std::vector<std::pair<std::string, std::string>>;

inline PackageFiles read_package_files(const std::filesystem::path &path) {
  mz_zip_archive archive{};
  CHECK(mz_zip_reader_init_file(&archive, path.string().c_str(), 0));
  PackageFiles files;
  for (mz_uint index = 0; index < mz_zip_reader_get_num_files(&archive);
       ++index) {
    mz_zip_archive_file_stat stat;
    CHECK(mz_zip_reader_file_stat(&archive, index, &stat));
    std::string text(static_cast<std::size_t>(stat.m_uncomp_size), '\0');
    CHECK(mz_zip_reader_extract_to_mem(&archive, index, text.data(),
                                       text.size(), 0));
    files.emplace_back(stat.m_filename, std::move(text));
  }
  mz_zip_reader_end(&archive);
  return files;
}

inline void write_package_files(const std::filesystem::path &path,
                                const PackageFiles &files) {
  mz_zip_archive archive{};
  CHECK(mz_zip_writer_init_file(&archive, path.string().c_str(), 0));
  for (const auto &[name, text] : files) {
    CHECK(mz_zip_writer_add_mem(&archive, name.c_str(), text.data(),
                                text.size(), MZ_NO_COMPRESSION));
  }
  CHECK(mz_zip_writer_finalize_archive(&archive));
  mz_zip_writer_end(&archive);
}
