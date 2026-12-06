#pragma once
// Which audio feature held the speaker when the device last reset, and the memory at that time. A copy in
// RTC memory outlives restarts, panics and watchdogs; a copy on the card outlives power loss. At boot the two
// tell a clean end from a session that a reset cut off, and the restart screen reports a cut-off once.
#if CROSSPOINT_AUDIOBOOK
#include <AudioSessionCore.h>

#include <cstddef>

namespace audiobook {

// AUDIO_OWNER's holder observer. Main loop.
void sessionHolderChanged(audiocore::AudioUser holder);
// Every main-loop pass: play and pause edges, memory samples and card refreshes.
void tickSessionRecord(bool storageFree);
// A feature has taken its session memory: record what is left.
void sampleSessionNow();
// enterDeepSleep(), once every feature was asked to stop and before the card shuts down.
void sessionBeforeSleep();
// The page turner asks to restart the device into the book. True while a session runs: the restart is refused.
bool declineRestartForSession();

// setup(), before HalSystem::begin() clears the last log lines.
void captureSessionAtReset();
// setup(), once the card, checkPanic(), the SD log, the language, the clock and the wake decision are done.
void reportSessionAtBoot(bool panicBoot);
// A reset cut off a running session: the boot shows AudioRestartActivity.
bool sessionReportPending();
const audiocore::ReportScreen& sessionReportScreen();
bool sessionReportSaved();                            // the boot added the session block to crash_report.txt
size_t sessionReportSentence(char* out, size_t cap);  // the translated sentence; 0 when nothing is pending

#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
// panic, wdt, restart, poweroff.
bool isSessionFault(const char* kind);
// Ends the device the way the fault would, with the audio session left open. Only wdt returns: a task on
// core 0 then starves the idle task until the task watchdog resets the chip.
void injectSessionFault(const char* kind);
#endif

}  // namespace audiobook
#endif
