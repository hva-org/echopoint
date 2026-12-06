#pragma once

#if CROSSPOINT_AUDIOBOOK

#include <string>

#include "activities/Activity.h"

// Shown once at boot after a reset cut off a running audio session: which feature stopped and why. After a
// panic it also shows the panic reason, as the crash screen does. Back goes Home.
class AudioRestartActivity final : public Activity {
  std::string panicReason;  // empty unless the boot followed a panic
  char sentence[160] = {};

 public:
  explicit AudioRestartActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("AudioRestart", renderer, mappedInput) {}
  void onEnter() override;
  void loop() override;
  void render(RenderLock&&) override;
};

#endif
