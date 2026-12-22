#pragma once

struct AppContext;

namespace app {

/// Before a frame is drawn: drops what closed documents kept, keeps changed
/// previews open and picks up what changed outside megatoy.
void begin_frame(AppContext &ctx);

/// After a frame is drawn: takes over what it changed, from the patch heard
/// to the settings, and saves what is remembered between runs.
void end_frame(AppContext &ctx);

} // namespace app
