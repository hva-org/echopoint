#pragma once

// esp-usb host options for EchoPoint. The prebuilt Arduino S31 libraries hold
// esp-usb 1.5.0 and an sdkconfig made for it; these sources replace it, and
// this header (force-included by library.json) sets the options they need.
// sdkconfig.h is `#pragma once`, so later includes keep these values.
#include "sdkconfig.h"

// USB audio class 2 dongles have configuration descriptors well over the
// prebuilt 256-byte limit, and enumeration refuses those.
#undef CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE
#define CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE 1024

// The balanced FIFO split leaves 512 bytes for periodic OUT; DAC playback
// endpoints declare more (776 on the Moondrop FreeDSP Mini).
#undef CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED
#define CONFIG_USB_HOST_HW_BUFFER_BIAS_PERIODIC_OUT 1

// The interrupt handler must re-arm an isochronous channel within one
// 125 us microframe; from flash it sometimes misses (esp-usb issue #654). Only
// the handler is in IRAM: the prebuilt usb_dwc_hal_* functions it calls still
// run from flash.
#define CONFIG_USB_HOST_ISR_HANDLER_IN_IRAM 1

// Kconfig defaults that esp-usb 1.5.0's sdkconfig does not have.
#define CONFIG_USB_HOST_CLIENT_EVENT_HANDLING_PER_CLIENT 1

// One reset attempt per external-hub port, the Kconfig default that esp-usb
// 1.5.0's sdkconfig does not have.
#ifndef CONFIG_USB_HOST_EXT_PORT_RESET_ATTEMPTS
#define CONFIG_USB_HOST_EXT_PORT_RESET_ATTEMPTS 1
#endif
