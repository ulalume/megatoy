#pragma once

#include "preferences_data.hpp"

#include <filesystem>

/// Reads the settings into `data`: what is not stored, or not readable, stays
/// as it is. False when there are settings and none could be read; their file
/// is then moved aside.
bool load_stored_preferences(const std::filesystem::path &file,
                             PreferenceData &data);

/// Writes the settings; the file stays as it was when that fails.
bool store_preferences(const std::filesystem::path &file,
                       const PreferenceData &data);
