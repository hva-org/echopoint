#pragma once

// The firmware's one speaker owner (lib/AudioCore/AudioOwnerCore.h): the audiobook player, Read
// Aloud and Read Along claim it before they play, and the one that held it is stopped. The audiobook
// records which feature stopped it (AudiobookService::stoppedBy()).

#if CROSSPOINT_AUDIOBOOK

#include <AudioOwnerCore.h>

namespace audiobook {

audiocore::AudioOwnerCore& audioOwner();

// A feature plays or waits for its output. A paused one does not count, though a paused Read Aloud can still
// synthesize into its buffer.
bool featurePlays();

}  // namespace audiobook

#define AUDIO_OWNER audiobook::audioOwner()

#endif
