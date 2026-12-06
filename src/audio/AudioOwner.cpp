#include "AudioOwner.h"

#if CROSSPOINT_AUDIOBOOK

#include <Logging.h>

#include "AudioSessionRecord.h"
#include "AudiobookService.h"
#if CROSSPOINT_TTS
#include "ReadAloudService.h"
#endif

namespace audiobook {
namespace {

using audiocore::AudioUser;

void stopAudiobook(const AudioUser takenBy) {
  if (AUDIOBOOK.isOpen()) AUDIOBOOK.closeFor(takenBy);
}

void pauseAudiobook(const audiocore::OutputCause cause) { AUDIOBOOK.pauseFor(cause); }

#if CROSSPOINT_TTS
// Read Aloud and Read Along share one service until they are split. stop() also retries the join of a
// task that would not stop.
void stopReadAloud(const AudioUser takenBy) {
  if (!READ_ALOUD.isActive() && !READ_ALOUD.tasksStuck()) return;
  LOG_INF("TTS", "Stopping: speaker claimed by feature %u", static_cast<unsigned>(takenBy));
  READ_ALOUD.stop();
}

void pauseReadAloud(const audiocore::OutputCause cause) { READ_ALOUD.pauseFor(cause); }
#endif

}  // namespace

audiocore::AudioOwnerCore& audioOwner() {
#if CROSSPOINT_TTS
  static audiocore::AudioOwnerCore owner(stopAudiobook, stopReadAloud, stopReadAloud, pauseAudiobook, pauseReadAloud,
                                         pauseReadAloud, sessionHolderChanged);
#else
  static audiocore::AudioOwnerCore owner(stopAudiobook, nullptr, nullptr, pauseAudiobook, nullptr, nullptr,
                                         sessionHolderChanged);
#endif
  return owner;
}

bool featurePlays() {
  if (AUDIOBOOK.isPlaying()) return true;
#if CROSSPOINT_TTS
  if (READ_ALOUD.isActive() && !READ_ALOUD.isPaused()) return true;
#endif
  return false;
}

}  // namespace audiobook

#endif
