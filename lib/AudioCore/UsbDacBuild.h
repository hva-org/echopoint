#pragma once

namespace audiocore {

// True in builds that carry the USB-C DAC output (ECHOPOINT_USB_DAC set to a non-zero value). Guard its
// branches with `if constexpr` so other builds drop them. Names: HAL_AUDIO_USB_DAC around code that calls API
// declared under it (HalAudio's and OutputLink's USB-C functions); the raw `FREEINK_DEVICE_METALIO_EINK4_PLUS &&
// ECHOPOINT_USB_DAC` where HalAudio.h cannot be included (driver, HalGPIO, boot recovery in main); ECHOPOINT_USB_DAC
// for strings and UI; HAS_USB_DAC inside `if constexpr`.
#if defined(ECHOPOINT_USB_DAC) && (ECHOPOINT_USB_DAC + 0)
inline constexpr bool HAS_USB_DAC = true;
#else
inline constexpr bool HAS_USB_DAC = false;
#endif

}  // namespace audiocore
