#pragma once

#include <filesystem>

namespace megatoy::workspace {
class Workspace;
}

namespace platform::web {

/// Folder that must remain available as the browser's default save target.
std::filesystem::path default_workspace_folder();

/// Gets the browser's storage ready on startup: the folder above, and the
/// folders imported earlier. True when `workspace` changed.
bool bootstrap_workspace(megatoy::workspace::Workspace &workspace);

} // namespace platform::web
