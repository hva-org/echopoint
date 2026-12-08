#include "AudioOwner.h"

#if CROSSPOINT_AUDIOBOOK

#include <I18n.h>
#include <Logging.h>

#include "AudioOutput.h"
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
// Read Aloud and Read Along share one session (ReadAloudSession): one hook stops or pauses whichever is open.
// stop() also retries the join of a task that would not stop.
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

void closeAll() {
  AUDIOBOOK.close();  // saves the position and stops playback
#if CROSSPOINT_TTS
  READ_ALOUD.stop();
#endif
#if HAL_AUDIO_USB_DAC
  OUTPUT_LINK.closeUsb();  // the USB host and the port must be released before the card or flash is taken
#endif
}

void silenceForSleep() {
  AUDIOBOOK.pause();
#if CROSSPOINT_TTS
  READ_ALOUD.stop();
#endif
}

void closeAffectedBy(const std::string& path) {
  // Web and WebDAV renames, moves and overwrites, and OPDS and plugin downloads, come through here.
  if (AUDIOBOOK.isAffectedBy(path)) AUDIOBOOK.close();
#if CROSSPOINT_TTS
  if (READ_ALOUD.isAffectedBy(path)) READ_ALOUD.stop();
#endif
}

void tickFeatures() {
  AUDIOBOOK.tick();
#if CROSSPOINT_TTS
  READ_ALOUD.tick();
#endif
}

bool tickUnattended(const unsigned long msSinceInput) {
  // Playback keeps the device awake, but not without end: after hours with no input (headphones gone quiet,
  // listener asleep) pause and let it sleep.
  constexpr unsigned long UNATTENDED_MS = 3UL * 60UL * 60UL * 1000UL;
  if (AUDIOBOOK.isPlaying() && msSinceInput >= UNATTENDED_MS) AUDIOBOOK.pause();
  bool busy = AUDIOBOOK.isPlaying();  // audiobooks play behind any screen
#if CROSSPOINT_TTS
  // A paused session is not work: it lets the CPU slow down and the device sleep.
  if (READ_ALOUD.isActive() && !READ_ALOUD.isPaused() && msSinceInput >= UNATTENDED_MS) READ_ALOUD.pause();
  busy = busy || READ_ALOUD.isSynthesizingOrPlaying();
#endif
  return busy;
}

void togglePlayback() {
#if CROSSPOINT_TTS
  // Read Aloud and an audiobook never run together; whichever is open takes the click.
  if (READ_ALOUD.isActive()) {
    READ_ALOUD.toggle();
    return;
  }
#endif
  if (AUDIOBOOK.isOpen()) AUDIOBOOK.toggle();
}

const char* userName(const AudioUser user) {
  switch (user) {
    case AudioUser::Audiobook:
      return tr(STR_AUDIOBOOK_NAME_AUDIOBOOK);
    case AudioUser::ReadAloud:
      return tr(STR_AUDIOBOOK_NAME_READ_ALOUD);
    case AudioUser::ReadAlong:
      return tr(STR_AUDIOBOOK_NAME_NARRATION);
    case AudioUser::None:
      break;
  }
  return "";
}

}  // namespace audiobook

#endif
