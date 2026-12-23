#pragma once

#include "ym2612/note.hpp"
#include "ym2612/patch.hpp"
#include <optional>

class AudioManager;

namespace patches {
class PatchSession;
}

namespace app {

/// Has the chip play the active patch, and notes on it.
class PatchPlayer {
public:
  PatchPlayer(const patches::PatchSession &session, AudioManager &audio)
      : session_(session), audio_(audio) {}

  /// Sends the patch when it sounds different from what the chip has; returns
  /// whether it was sent. One the audio refuses is tried again next time.
  bool update();
  /// Starts `note` at full velocity on the patch as it is now.
  bool note_on(ym2612::Note note);

private:
  const patches::PatchSession &session_;
  AudioManager &audio_;
  /// What the chip has; none before the first.
  std::optional<ym2612::Patch> sent_;
};

} // namespace app
