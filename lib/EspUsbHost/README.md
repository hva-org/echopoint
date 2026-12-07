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
- its interrupt handler runs from flash, so isochronous streams lose packets
  on a high-speed port (esp-usb issue #654).

The interrupt handler is now in IRAM, but the prebuilt HAL functions it calls
are not: they still run from flash.

This copy can go once the prebuilt esp-usb has all three fixes above.

`include/echopoint_usb_host_config.h` sets the options that fix this: a
1024-byte control transfer size, a FIFO split with more room for periodic OUT,
and the interrupt handler in IRAM. It also sets two defaults that the prebuilt
sdkconfig lacks.

The linker takes these objects before the prebuilt archive, so no member of
`libespressif__usb.a` is pulled in.
