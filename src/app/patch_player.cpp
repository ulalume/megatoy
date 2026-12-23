#include "app/patch_player.hpp"

#include "audio/audio_manager.hpp"
#include "patches/patch_session.hpp"

namespace app {

bool PatchPlayer::update() {
  const auto patch = session_.played_patch();
  if (sent_ && ym2612::same_sound(*sent_, patch)) {
    return false;
  }
  // By the way notes take: only the audio thread writes to the chip.
  if (!audio_.submit(audio::AudioCommand::apply_patch(
          patch.global, patch.channel, patch.instrument))) {
    return false;
  }
  sent_ = patch;
  return true;
}

bool PatchPlayer::note_on(ym2612::Note note) {
  update();
  return audio_.submit(audio::AudioCommand::note_on(note, 127));
}

} // namespace app
