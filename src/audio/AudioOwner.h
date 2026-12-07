#pragma once

// The firmware's one speaker owner (lib/AudioCore/AudioOwnerCore.h): the audiobook player, Read
// Aloud and Read Along claim it before they play, and the one that held it is stopped. The audiobook
// records which feature stopped it (AudiobookService::stoppedBy()).

#if CROSSPOINT_AUDIOBOOK

#include <AudioOwnerCore.h>

#include <string>

namespace audiobook {

audiocore::AudioOwnerCore& audioOwner();

// A feature plays or waits for its output. A paused one does not count, though a paused Read Aloud can still
// synthesize into its buffer.
bool featurePlays();

// One call for each place outside the features that stops, ticks or toggles all of them.

// Saves the audiobook's place and ends every session: a restart, a screen that takes the SD card, and sleep once
// the sleep screen is drawn.
void closeAll();
// The first step of sleep: the audiobook pauses (silent during the sleep screen; closeAll() follows), and Read
// Aloud stops before Bluetooth and the card do.
void silenceForSleep();
// Before `path` is changed or removed: ends the sessions that read from it.
void closeAffectedBy(const std::string& path);
// The main loop's pass of every feature.
void tickFeatures();
// Pauses a feature that has played this long without input. Returns whether a feature keeps the device awake.
bool tickUnattended(unsigned long msSinceInput);
// The power button's play/pause: the feature with an open session takes it.
void togglePlayback();
// A feature's name as the screens show it: "Audiobook", "Read Aloud" or "Book narration"; empty for None.
const char* userName(audiocore::AudioUser user);

}  // namespace audiobook

#define AUDIO_OWNER audiobook::audioOwner()

#endif
