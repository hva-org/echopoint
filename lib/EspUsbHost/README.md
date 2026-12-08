# EspUsbHost

Espressif's USB Host Library, `host/usb` from
[esp-usb](https://github.com/espressif/esp-usb) at commit `6367427`
(master after 1.6.1, with the interrupt-handler-in-IRAM change, PR #659).
Apache-2.0, see `LICENSE`. `include/`, `private_include/` and `src/` are
unchanged copies; `include/echopoint_usb_host_config.h` and `library.json`
are ours.

It is built only for the Metalio E-Ink 4 Plus envs that set
`ECHOPOINT_USB_DAC`, for the USB-C DAC output (`lib_ignore` everywhere else).
It replaces the prebuilt esp-usb 1.5.0 in the Arduino S31 libraries, which
cannot run a USB audio class 2 DAC:

- enumeration refuses configuration descriptors over 256 bytes;
- the balanced FIFO split limits periodic OUT endpoints to 512 bytes;
- it cannot put the transfer buffers in PSRAM on the S31 (esp-usb 1.6.0 added
  that), so a session keeps about 10 KB more in internal RAM.

This copy can go once the prebuilt esp-usb has all three fixes above.

`include/echopoint_usb_host_config.h` sets the options that fix this: a
1024-byte control transfer size, a FIFO split with more room for periodic OUT,
and the transfer buffers in PSRAM. It also sets two defaults that the prebuilt
sdkconfig lacks. It is force-included by a compiler flag, which PlatformIO's
dependency scan and build cache key do not follow: after editing it, bump
`ECHOPOINT_USB_HOST_CONFIG_REV` in `library.json`, or the old objects stay in
`.pio/build` and come back from `.cache`.

The interrupt handler stays in flash. In IRAM (PR #659, the fix for esp-usb
issue #654, lost isochronous packets) it and its callbacks took 3.2 KB of
internal RAM in every output mode. The USBDAC stream log's skip and bad counts
show lost packets. `hcd_dwc.c` keeps `_buffer_fill` and `_buffer_exec` in IRAM
either way (1.2 KB).

The linker takes these objects before the prebuilt archive, so no member of
`libespressif__usb.a` is pulled in.
