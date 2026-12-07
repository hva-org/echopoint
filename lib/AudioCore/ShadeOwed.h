#pragma once
// Which sentence or clip highlight the reader's page owes. Pure: the reader feeds it, the host tests every case
// in which no highlight is owed.
#include <cstdint>

namespace audiocore {

// A unit of a read-aloud session (a sentence or a clip) as one value; NO_UNIT is none.
inline constexpr uint64_t NO_UNIT = UINT64_MAX;
constexpr uint64_t unitKey(const uint32_t gen, const uint32_t id) { return (static_cast<uint64_t>(gen) << 32) | id; }

struct ShadeUnits {
  bool playing = false;  // the output has published a unit
  uint32_t playingGen = 0;
  uint32_t playingId = 0;
  uint32_t readerGen = 0;   // the generation the reader asked for last (a start or a skip)
  bool readerUnit = false;  // the reader has moved to a unit of it
  uint32_t readerId = 0;
};

// The unit whose highlight is owed: the one read now. Before the sound, and right after a skip while the unit
// from before it still counts as read, the one the reader moved to. A generation newer than the reader's is a
// unit it does not know of: still owed, so a watch sees it.
constexpr uint64_t shadeTarget(const ShadeUnits& u) {
  if (u.playing && static_cast<int32_t>(u.playingGen - u.readerGen) >= 0) return unitKey(u.playingGen, u.playingId);
  return u.readerUnit ? unitKey(u.readerGen, u.readerId) : NO_UNIT;
}

// `shown`: the unit of the last highlight drawn. `settled`: the last unit that needs none (a silence, unknown
// offsets, the readiness wait, a picture page).
constexpr bool shadeOwed(const uint64_t target, const uint64_t shown, const uint64_t settled) {
  return target != NO_UNIT && target != shown && target != settled;
}

// What the reader shows, for whether a highlight can be owed on it at all.
struct ShadeView {
  bool covered = false;   // another screen or the toolbar is over the page
  bool pageReady = true;  // the followed chapter has pages and is not the end of the book
  bool following = true;  // the view follows the speech
  bool styleOff = false;  // the highlight style is Off
  bool paused = false;    // the session is paused
  bool starting = false;  // the session waits for its output, voice or narration
};

// No highlight need follow on this view.
constexpr bool shadeExempt(const ShadeView& v) {
  return v.covered || !v.pageReady || !v.following || v.styleOff || v.paused || v.starting;
}

// A start's sound may begin: the page cannot show a highlight (covered, browsed away, style Off), or the reader
// has moved to a unit whose highlight is drawn or needs none. Before the reader has a unit, and while the
// followed chapter loads, the sound waits.
constexpr bool firstSoundFree(const ShadeView& v, const uint64_t target, const bool owed) {
  if (v.covered || !v.following || v.styleOff) return true;
  return target != NO_UNIT && !owed;
}

}  // namespace audiocore
