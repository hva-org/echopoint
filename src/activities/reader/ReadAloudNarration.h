#pragma once

// A book's own narration (EPUB 3 Media Overlays, as focus-readalong writes them): found in the
// package document once per book, and each chapter's clips mapped to its text when reading gets
// there. Main loop only.

#if CROSSPOINT_TTS

#include <Epub.h>

#include <cstdint>
#include <string>
#include <vector>

#include "audio/ReadAloudService.h"

namespace readaloud {

// What Read Aloud Settings shows about the narration.
struct NarrationInfo {
  enum class Status : uint8_t {
    None,              // no narration: the voice reads
    Ready,             // the narration plays
    AudioUnsupported,  // an audio format the player cannot decode: the voice reads
    Protected,         // encrypted narration: the voice reads
    Unreadable,        // a broken package or compressed audio: the voice reads
  };
  Status status = Status::None;
  std::string narrator;
  uint32_t durationMs = 0;  // 0 when the book does not say
  uint16_t narratedChapters = 0;
  uint16_t chapters = 0;
  uint16_t mp3Tracks = 0;
  uint16_t mp4Tracks = 0;
  uint16_t otherTracks = 0;
};

class NarrationBook {
 public:
  // Reads the package of `epub`, unless this book was read last.
  const NarrationInfo& inspect(const Epub& epub);
  const std::vector<NarrationTrack>& tracks() const { return tracks_; }
  // The first chapter at or after `spine` with narration, or -1.
  int narratedFrom(int spine) const;
  // The clips of chapter `spine` with their text ranges. Null without narration or when its files
  // cannot be read. Takes the time to parse two files of the chapter.
  NarrationSpinePtr loadSpine(const Epub& epub, int spine) const;
  // The player could not decode the audio: the voice reads this book from now on.
  void markAudioUnsupported();

 private:
  struct Chapter {
    uint16_t spine;
    std::string smilPath;
    std::string contentPath;
  };
  NarrationInfo::Status findTracks(const Epub& epub, const std::vector<std::string>& paths,
                                   const std::vector<std::string>& mediaTypes);

  std::string bookPath_;
  NarrationInfo info_;
  std::vector<NarrationTrack> tracks_;
  std::vector<std::string> trackPaths_;
  std::vector<Chapter> chapters_;  // in spine order
};

}  // namespace readaloud

#endif
