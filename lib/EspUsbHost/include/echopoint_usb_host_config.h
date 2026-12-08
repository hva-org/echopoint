#pragma once

// esp-usb host options for EchoPoint. The prebuilt Arduino S31 libraries hold
// esp-usb 1.5.0 and an sdkconfig made for it; these sources replace it, and
// this header (force-included by library.json) sets the options they need.
// sdkconfig.h is `#pragma once`, so later includes keep these values. After
// editing this file, bump ECHOPOINT_USB_HOST_CONFIG_REV in library.json: the
// force-include is not in PlatformIO's dependency scan or build cache key.
#include "sdkconfig.h"

// USB audio class 2 dongles have configuration descriptors well over the
// prebuilt 256-byte limit, and enumeration refuses those.
#undef CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE
#define CONFIG_USB_HOST_CONTROL_TRANSFER_MAX_SIZE 1024

// The balanced FIFO split leaves 512 bytes for periodic OUT; DAC playback
// endpoints declare more (776 on the Moondrop FreeDSP Mini).
#undef CONFIG_USB_HOST_HW_BUFFER_BIAS_BALANCED
#define CONFIG_USB_HOST_HW_BUFFER_BIAS_PERIODIC_OUT 1

// CONFIG_USB_HOST_ISR_HANDLER_IN_IRAM stays off: it put the handler and its
// callbacks in IRAM, 3.2 KB of internal RAM in every output mode (IRAM and DRAM
// share the S31's SRAM), enough to refuse a book's narration on the speaker.
// From flash an isochronous re-arm can miss its microframe (esp-usb issue
// #654); the USBDAC stream log counts that as skip and bad.

// Transfer buffers and descriptor lists in PSRAM, which the S31's USB DMA can
// reach: a session then keeps about 10 KB less in internal RAM.
#define CONFIG_USB_HOST_DWC_DMA_CAP_MEMORY_IN_PSRAM 1

// Kconfig defaults that esp-usb 1.5.0's sdkconfig does not have.
#define CONFIG_USB_HOST_CLIENT_EVENT_HANDLING_PER_CLIENT 1

// One reset attempt per external-hub port, the Kconfig default that esp-usb
// 1.5.0's sdkconfig does not have.
#ifndef CONFIG_USB_HOST_EXT_PORT_RESET_ATTEMPTS
#define CONFIG_USB_HOST_EXT_PORT_RESET_ATTEMPTS 1
#endif
