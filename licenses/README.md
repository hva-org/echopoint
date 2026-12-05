# Firmware licenses

CrossPoint's original code uses the MIT license in the root `LICENSE` file.
Third-party code and assets keep their own licenses.
The combined firmware executable uses GPLv3 because it includes wolfSSL.

Each release license file (`LICENSE-<device>` from 2.3.0-echo.1, `LICENSE` before) includes the full license texts and third-party notices.
Short references in the source point to the notices in this directory.
These notices do not change the original licenses or grant extra permissions.

## Source for a release

Corresponding Source means the source and scripts needed to rebuild the firmware.
GitHub provides a source archive for each release tag.
That archive contains CrossPoint's code and patches, but it omits submodule contents and downloaded libraries.

The release license file identifies the source revision and the SDK revision.
It also lists the source packages for the libraries that PlatformIO downloads.
Keep these sources and this license file available with the firmware downloads.

To build the same source revision:

1. Clone the repository with `git clone --recursive https://github.com/hva-org/echopoint.git`.
2. Select the release tag with `git checkout <release-tag>`.
3. Download the matching SDK with `git submodule update --init --recursive`.
4. Follow `docs/contributing/getting-started.md` for the build tools.
5. Build the release firmware with `pio run -e metalio_eink4_plus-audiobook-gh_release` (Metalio E-Ink 4 Plus)
   or `pio run -e metalio_eink4-audiobook-gh_release` (Metalio E-Ink 4).

From 2.3.0-echo.1 each device has its own license file, `LICENSE-metalio_eink4_plus` or
`LICENSE-metalio_eink4`; earlier releases have one `LICENSE` file.
From 2.3.0-echo.1, and in the earlier Plus betas (tags `plus-<version>`), the SDK is the fork
named in `.gitmodules`: run `git submodule sync --recursive` before step 3, and build with
PlatformIO Core 6.2.0.

`platformio.ini` selects the platform, dependency versions, build flags, and patch scripts.
The source packages listed in the release file include third-party code that the GitHub source archive omits.
The `scripts/` directory contains CrossPoint's changes to those dependencies.

## Third-party material

| Material | License and notices |
| --- | --- |
| wolfSSL and wolfCrypt | GPL-2.0-or-later. CrossPoint selects GPLv3 for the combined firmware. |
| Arduino-ESP32 and WebSockets | LGPL-2.1-or-later, with separate terms for some framework files. |
| NimBLE-Arduino, PNGdec, and JPEGDEC | Apache-2.0 and the applicable upstream notices. |
| ArduinoJson, SdFat, QRCode, Expat, and miniz | MIT and the original copyright notices. |
| uzlib | Zlib-style terms in the source files. |
| FreeInk SDK | MIT, with separate licenses for third-party code and assets. |
| FreeType | FreeType License in `freeink-sdk/libs/font/FreeInkFont/third_party/freetype/FTL.TXT`. |
| stb_truetype | MIT or its public-domain alternative. |
| ESP-IDF | Apache-2.0 and separate terms for some components. |
| GCC runtime libraries | Their source grants include the GCC Runtime Library Exception. |
| Copied utilities, browser code, and Unicode data | `borrowed-code.txt`. |
| Built-in fonts and SD card fonts | `fonts.txt`. |
| Hyphenation data | `hyphenation.txt`. |
| Lucide and Feather icons | `freeink-sdk/libs/assets/Icons/lucide/LICENSE`. |
| minimp3 (`lib/minimp3`) | CC0-1.0 in `lib/minimp3/LICENSE`. Built into the EchoPoint audiobook firmware. |
| FAAD2 (`lib/faad2`) | GPL-2.0-or-later in `lib/faad2/COPYING`; compatible with the GPLv3 firmware. Built into the EchoPoint audiobook firmware. |
| Sonic (`lib/sonic`) | Apache-2.0 in `lib/sonic/LICENSE`. Built into the EchoPoint audiobook firmware. |
| vtts (`lib/vtts`) | Apache-2.0 in `lib/vtts/LICENSE`, notices in `lib/vtts/NOTICE`. Built into the EchoPoint read-aloud firmware. |
| EPDiy (`freeink-sdk/libs/display/epdiy`) | LGPL-3.0 in its `LICENSE`; the S31 port's changes in its `FREEINK.md`. Built into the Metalio E-Ink 4 Plus firmware only. |
| Metalio E-Ink 4 Plus vendor firmware | MIT in `metalio_eink4_plus/vendor-firmware-MIT.txt`, for the vendor code and waveform tables in the EPDiy port. Plus firmware only. |
| CMU Pronouncing Dictionary | BSD-2-Clause in `cmudict.txt`. The English word list (`lex_en.bin` in the voices download) is built from it. |

The read-aloud voices (`echopoint-voices-<version>.zip` on the release page) are vtts v0.13.0 model files under Apache-2.0.
They are not part of the firmware: the user copies them to the SD card.
The voices download carries copies of `lib/vtts/LICENSE`, `lib/vtts/NOTICE` and `cmudict.txt`, as `LICENSE-vtts.txt`, `NOTICE-vtts.txt` and `cmudict.txt`.

The release file includes the notices from the installed dependency versions.
Keep original notices when you update or copy third-party code.
If you change third-party code, identify the changes under its license terms.

## Fonts and data

Font licenses apply to converted fonts and subsets as well as the source fonts.
Keep `fonts.txt` with font copies that you distribute.
The font release workflow attaches the same notices as a release asset named `LICENSE`.
If you update the catalog or source fonts, update `fonts.txt` from the original font notices.

A Reserved Font Name is a name that the font owner protects.
Format conversion can require a new font name or permission from the owner.
The notices do not grant permission to use a reserved name.

Russian, Swedish, and Ukrainian hyphenation patterns use LPPL terms.
Their compatibility with the combined GPL firmware remains an open question.
The source requirements for some platform binary libraries also remain open.
Keep these questions separate from the notice changes.

## Release files

Run `python3 scripts/build_release_license.py --env <environment> --output <path>` after the firmware build.
The script reads the installed dependency notices and writes the license file for that environment.
It does not download packages or create another source archive.

For every release, including pre-releases, the workflow attaches each device's license file beside its firmware file.
