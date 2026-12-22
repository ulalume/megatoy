#pragma once

#include <string>

namespace platform {

/// Opens `url` in the default browser. Anything but http and https is
/// ignored: file:// would give access to local files.
void open_url(const std::string &url);

} // namespace platform
