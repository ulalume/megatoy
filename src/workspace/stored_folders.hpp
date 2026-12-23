#pragma once

#include <filesystem>

namespace megatoy::workspace {

class Workspace;

/// Where patches are saved in the browser's storage by default. The workspace
/// always keeps it.
std::filesystem::path my_patches_folder();

/// Gets the browser's storage ready on startup, and gives `workspace` the
/// folder above and those imported earlier. True when it changed.
bool add_stored_folders(Workspace &workspace);

} // namespace megatoy::workspace
