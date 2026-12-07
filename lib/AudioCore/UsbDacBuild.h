#pragma once

namespace audiocore {

// True in builds that carry the USB-C DAC output (ECHOPOINT_USB_DAC set to a non-zero value). Guard its
// branches with `if constexpr` so other builds drop them.
#if defined(ECHOPOINT_USB_DAC) && (ECHOPOINT_USB_DAC + 0)
inline constexpr bool HAS_USB_DAC = true;
#else
inline constexpr bool HAS_USB_DAC = false;
#endif

}  // namespace audiocore
