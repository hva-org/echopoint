<h1 align="center"><img src="docs/images/echopoint/banner.svg" alt="EchoPoint: read and listen on the Metalio E-Ink 4, with on-device read aloud (TTS) and an audiobook player" width="100%"></h1>

<table>
  <tr>
    <td align="center" width="20%"><img src="docs/images/echopoint/screens/read-aloud.png" alt="Illustration of read aloud: the control center over a book page, with a Read Aloud card showing Playing - 1x and a close button, previous paragraph, pause and next paragraph buttons, then the audiobook card, the volume slider and the quick settings. Below the panel, the sentence being read is underlined." width="170"><br><sub><b>Read aloud</b></sub></td>
    <td align="center" width="20%"><img src="docs/images/echopoint/screens/player.png" alt="Illustration of the audiobook player: book title, chapter, chapter slider with elapsed and remaining minutes, previous chapter, back 30 seconds, play/pause, forward 30 seconds and next chapter buttons, then speed, chapter list, output and volume controls." width="170"><br><sub><b>Player</b></sub></td>
    <td align="center" width="20%"><img src="docs/images/echopoint/screens/control-center.png" alt="Illustration of the control center swiped down over a book page: a Read Aloud card that is not playing, with its paragraph buttons, then an audiobook card with the title and chapter, a chapter slider, transport buttons, a volume slider and an output button." width="170"><br><sub><b>Control center</b></sub></td>
    <td align="center" width="20%"><img src="docs/images/echopoint/screens/bt-headphones.png" alt="Illustration of the Bluetooth Headphones screen: Audio Output set to Headphones, My Headphones connected, Forget Headphones, Scan for Headphones, Test Sound and Module Log." width="170"><br><sub><b>Bluetooth headphones</b></sub></td>
    <td align="center" width="20%"><img src="docs/images/echopoint/screens/chapters.png" alt="Illustration of the chapter list with Chapter 3 selected." width="170"><br><sub><b>Chapter list</b></sub></td>
  </tr>
</table>
<p align="center"><sub>Illustrations drawn from the firmware's layout code and English strings, not device screenshots: the elements and labels match the device; fonts and gray shading differ slightly.</sub></p>

Read and listen on the Metalio E-Ink 4: the CrossPoint e-book reader, an
audiobook player, and read aloud that speaks your EPUB books with voices that
run on the device. Both play through the built-in speaker or Bluetooth
headphones.

[![Latest release](https://img.shields.io/github/v/release/hva-org/echopoint?label=release)](https://github.com/hva-org/echopoint/releases/latest)
[![CI (build)](https://img.shields.io/github/actions/workflow/status/hva-org/echopoint/ci.yml?branch=develop&label=CI%20%28build%29)](https://github.com/hva-org/echopoint/actions/workflows/ci.yml?query=branch%3Adevelop)
[![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-blue)](licenses/README.md)

EchoPoint is an unofficial fork of
[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader),
the open-source e-reader firmware. It is built on the
[FreeInk SDK](https://github.com/Free-Ink/freeink-sdk) and runs on one device:
the **Metalio E-Ink 4** (ESP32-S3, 16 MB flash, 8 MB PSRAM).

CrossPoint focuses on reading and leaves other features to forks
(see [SCOPE.md](SCOPE.md)). Audio playback and text-to-speech are outside that
focus, as are games, so EchoPoint adds them for the Metalio E-Ink 4 and keeps
the rest of CrossPoint.

EchoPoint is not affiliated with CrossPoint, Xteink or Metalio.
The menus on the device still say "CrossPoint".

> [!TIP]
> **[Download the latest firmware](https://github.com/hva-org/echopoint/releases/latest)**:
> the `echopoint-<version>-metalio_eink4.bin` file on the release page. Release
> 2.0.0-echo.1 was tested on a Metalio E-Ink 4 on 2026-11-27. Read aloud needs
> [2.0.0-echo.2](https://github.com/hva-org/echopoint/releases/tag/2.0.0-echo.2) or later and the voices file from the same
> release page.

## What EchoPoint adds

- **Read aloud** for EPUB books, with text-to-speech that runs on the device
  ([vtts](https://github.com/tuanpmt/vtts)); nothing is sent to the internet.
  - Voices for English, Vietnamese, and Vietnamese with English words, each in
    a small (S) and a larger (M) size. **Auto** picks the voice from the book's
    language.
  - Reading starts at the page you are on and goes a sentence at a time. The
    sentence being spoken is underlined (or shaded), and the page turns when the
    speech reaches the next one.
  - Turning pages yourself only moves the view: reading goes on, and **Go to
    Reading Position** brings you back.
  - Reading continues while the reader menu or the control center is open;
    leaving the book stops it.
  - Speed from 0.75× to 2×. Play, pause, previous and next paragraph, and stop
    in the control center.
  - The voices are AI-generated (vtts models), not recordings of real people.
  - A book with its own narration (EPUB 3 Media Overlays with MP3, M4A or M4B
    audio) plays that recording instead, with the same highlight and page turns.
- **Audiobook player** for `.mp3`, `.m4b` and `.m4a` files (MP3, AAC-LC and
  HE-AAC; mono or stereo).
  - A folder of MP3 files is one book. Its files play in name order, with
    numbers sorted by value ("Part 2" before "Part 10"), and each file is a
    chapter. An M4B or M4A file uses the chapters stored in it.
  - Play and pause, 30-second skips, previous and next chapter, a chapter
    list, and a slider to move within the current chapter.
  - Speed from 0.75× to 2× in steps of 0.25×, without changing the pitch.
  - Volume slider and the device's volume keys.
  - Each book remembers its position.
  - The book keeps playing while you read or browse. The device stays awake
    while a book plays. After three hours without input, the book pauses so
    the device can sleep.
- **Speaker output** through the board's audio module.
- **Bluetooth headphones**: scan, pick and save a pair, then switch between the
  speaker and the headphones from the control center or the Bluetooth
  Headphones screen. The output button in the player opens that screen.
- **Control center**: swipe down from the top edge for the audiobook card and,
  while a book is open and read aloud is enabled, the read-aloud card above it.
  Each card shows what is playing and has its play, pause and skip buttons
  below it. You can also move in the chapter, change the volume and switch the
  output.
- **Power button**: set a short click or a double click to play or pause the
  open book, or reading aloud, from any screen.
- **Games**: Sudoku, Minesweeper, 2048, Solitaire and Nonogram, played by touch
  and saved when you leave them.

Audio goes out as 16 kHz mono, which suits speech more than music.
Which headphones work depends on the board's Bluetooth audio module.

### How the audio gets out

![EchoPoint reads the book from the SD card, decodes it on the ESP32-S3 and sends 16 kHz mono audio over I2S to the board's Bluetooth audio module, which plays it on the speaker or sends it to Bluetooth headphones.](docs/images/echopoint/audio-path.svg)

The speaker and the headphones both go through the board's Bluetooth audio
module. EchoPoint sends it commands over UART2 to choose the output and to
pair headphones, and streams the audio to it over I2S.

## Everything from CrossPoint

EchoPoint keeps the CrossPoint reader. On the Metalio E-Ink 4 this includes:

- **Reader engine**: EPUB 2/3 with images, hyphenation, kerning, tables, CJK
  ruby, footnotes, bookmarks, go-to-percent, auto page turn, orientation and
  focus reading. It also opens `.xtc`/`.xtch`, `.txt` and `.bmp` files.
- **Touch**: follow links, look up words in a
  [StarDict dictionary](docs/dictionary.md), highlight text and save clippings.
- **Custom fonts** from the SD card (see [SD card fonts](docs/sd-card-fonts.md)).
- **Library**: title and author search, recent and alphabetical views, and a
  folder browser.
- **Wireless**: file transfer web page, WebDAV, Calibre wireless, OPDS
  catalogs, settings in the browser, and KOReader progress sync.
- **USB Drive mode** for the SD card, and **Bluetooth page turners**.
- **Customization**: themes, sleep screens, button mapping, more than 30 UI
  languages, and [SD card plugins](docs/sd-plugins.md).

The [CrossPoint project](https://github.com/crosspoint-reader/crosspoint-reader#readme)
has the full feature list. The [User Guide](USER_GUIDE.md) explains how to use
them.

## Install

Download the firmware from the
[latest release](https://github.com/hva-org/echopoint/releases/latest). Each release has
one firmware file, `echopoint-<version>-metalio_eink4.bin` (for example
`echopoint-2.1.0-echo.1-metalio_eink4.bin`), and a `LICENSE` file. From
2.0.0-echo.2, releases also have the read-aloud voices,
`echopoint-voices-<version>.zip`.

**If the device already runs EchoPoint or CrossPoint** (a version with
**SD Card Firmware Update**):

1. Copy the `.bin` file to the SD card.
2. On the device, open **Settings → System → SD Card Firmware Update** and
   pick the file.
3. Keep the device powered until it restarts.

The update refuses CrossPoint or EchoPoint firmware that was built for a
different device.

**Read-aloud voices**: unzip `echopoint-voices-<version>.zip` and copy its
`voices` folder to the root of the SD card, so that the card has
`/voices/vtts-en-nuen-s-v0.11.q8.vtts` and the other files. Keep the file
names. The voices take about 13 MB of the card.

**Updates over Wi-Fi**: **Settings → System → Check for Updates** installs
the newest full release from this repository. It does not offer pre-releases;
install those from the SD card.

**First install from the stock Metalio firmware**: there is no web installer.
Build the release and flash it over USB with PlatformIO; see
[Build from source](#build-from-source). This repository does not document a
way back to the stock firmware.

## Using audiobooks

1. Copy your books to the SD card, for example with USB Drive mode or the file
   transfer web page. Give each MP3 book its own folder. An M4B or M4A file is
   a book on its own, wherever it is.
2. Open **Browse Files** and select a book file. The player opens and starts
   playing. A book you played before continues where it stopped.
3. In the player, the large round button plays or pauses. **Confirm** also
   plays or pauses, and **Up**/**Down** change the volume. **Back** leaves the
   player; the book keeps playing.
4. To use headphones, open **Settings → Connectivity → Bluetooth Headphones**
   and choose **Scan for Headphones**. Select your headphones; once they
   connect, they are saved and become the output.
5. To go back to the speaker, tap the output button in the control center, or
   select **Audio Output** in the Bluetooth Headphones screen.

See [Audiobooks in the User Guide](USER_GUIDE.md#39-audiobooks-echopoint) for
the details.

## Using read aloud

1. Copy the `voices` folder to the SD card (see [Install](#install)).
2. Open an EPUB book and open the reader menu (**Confirm**, or tap the middle
   of the page). Choose **Read Aloud Settings**, turn on **Enable Read Aloud**,
   and go back. The first time, the firmware copies the English word list into
   its flash memory, which takes about 20 seconds.
3. In the reader menu, choose **Start Read Aloud**. The voice loads in a few
   seconds and reading starts at the page shown. The same menu row then pauses
   and resumes.
4. Swipe down from the top edge for the control center: previous paragraph,
   play/pause, next paragraph, and **×** to stop reading. The volume slider is
   below.
5. Read Aloud Settings also has the voice, the voice size (S starts faster, M
   sounds better), the speed and the highlight style.

See [Read Aloud in the User Guide](USER_GUIDE.md#310-read-aloud-echopoint) for
the details.

## Metalio E-Ink 4 Plus (beta)

EchoPoint also runs on the Metalio E-Ink 4 Plus (ESP32-S31, 4.7" panel),
with the reader, audiobooks, the speaker, Bluetooth headphones, read
aloud and the games. The Plus builds come from the `feat/metalio-eink4-plus` branch, on top
of CrossPoint's own Plus work, which is not released upstream yet. This
section is only in that branch's README.
They are published as separate **beta pre-releases** whose tags start with
`plus-` (for example `plus-2.1.0-echo.1`). The E-Ink 4 releases and **Check
for Updates** never offer them.

Each Plus beta has:
- `echopoint-plus-<version>-metalio_eink4_plus-full.bin`: the full flash
  image for the first install over USB;
- `echopoint-plus-<version>-metalio_eink4_plus.bin`: the firmware alone, for
  later updates from the SD card;
- the read-aloud voices and `LICENSE`, as in the E-Ink 4 releases.

**First install** (over USB, from the stock or any other non-EchoPoint
firmware; it replaces the firmware and the partition table):

1. Install `esptool` 5.4 or newer (`pip install esptool`). esptool 5.4.0 has
   written these images to a device at their own offsets; the single
   full-image command below has not been run on a device yet.
2. Connect the device by USB. Back up the whole flash first:
   `esptool --chip esp32s31 read-flash 0 0x1000000 metalio-plus-backup.bin`.
   Keep this file: it is the only way back to the previous firmware.
3. Flash the full image:
   `esptool --chip esp32s31 write-flash 0x0 echopoint-plus-<version>-metalio_eink4_plus-full.bin`.
   It also erases the device's settings memory (NVS): the key that protected
   books are tied to and the BLE page-turner pairings. Settings and Wi-Fi
   networks are on the SD card and stay. Use it once, for the first install,
   and update later betas from the SD card.
4. Copy the `voices` folder to the SD card for read aloud (see [Install](#install)).

**Updates**: copy the new `echopoint-plus-<version>-metalio_eink4_plus.bin`
to the SD card and use **Settings → System → SD Card Firmware Update**.
**Check for Updates** does not find Plus betas yet. If a later beta changes
the partition table, its notes will say so and ask for another USB install.

**Beta notes**:
- Full refreshes and the sleep screen redraw in one pass, without the triple
  black-and-white flash. Each time a menu, the toolbar or another screen
  follows a book page, the panel flashes black and white once. This removes
  the page's ink so it leaves no ghost.
- The frontlight now uses its full range: the same brightness setting is
  much brighter than in earlier betas. Lower it after updating.
- Building the Plus firmware needs PlatformIO Core 6.2.0. Check out the
  release tag (`git checkout plus-<version>`), then run
  `git submodule sync --recursive` and `git submodule update --init --recursive`:
  the Plus line uses an SDK fork, `hva-org/freeink-sdk`. Then build
  `metalio_eink4_plus-audiobook-gh_release`.

## Build from source

Set up the toolchain first; see
[Getting Started](docs/contributing/getting-started.md). Then build a release
and flash it over USB (replace `2.1.0-echo.1` with the release you want):

```sh
git clone --recursive https://github.com/hva-org/echopoint.git
cd echopoint
git checkout 2.1.0-echo.1
git submodule update --init --recursive
pio run -e metalio_eink4-audiobook-gh_release -t upload
```

This gives the same firmware as the release file, so **Check for Updates**
offers the next full release. For development, build
`metalio_eink4-audiobook-tts` (or `metalio_eink4-audiobook`, without read
aloud) instead: it adds debug logging and reports a `-dev-<branch>-<sha>`
version.

## Releases

How a release is made:

1. Set the version in `platformio.ini`, section `[crosspoint]`. The format is
   `<version>-echo.<n>`, for example `2.1.0-echo.1`. Up to 2.0.0-echo.2 the
   version was the CrossPoint release EchoPoint builds on; from 2.1.0-echo.1
   EchoPoint raises it for its own feature releases. `<n>` counts the builds
   of one version.
2. Publish a GitHub release whose tag is exactly that version, without a `v`.
   Mark untested builds as pre-releases.
3. The [release workflow](.github/workflows/release.yml) builds the firmware
   and attaches `echopoint-<version>-metalio_eink4.bin` and `LICENSE` to the
   release.
4. Attach the read-aloud voices by hand as `echopoint-voices-<version>.zip`.
   It holds one folder, `echopoint-voices-<version>`, with:
   - `voices/`: the six voice files that the firmware loads (names in
     `src/audio/ReadAloudService.cpp`), from the
     [vtts v0.13.0 release](https://github.com/tuanpmt/vtts/releases/tag/v0.13.0)
     and checked against its `SHA256SUMS`, and the English word list
     `lex_en.bin`. The vtts release has no word list: build it from the vtts
     source at tag v0.13.0 with
     `uv run python scripts/frontend/build_lexicon.py --out lex_en.bin`
     (CMUdict at commit 74790861). The 2.0.0-echo.2 file has SHA-256
     `334d4ddd…ac25c2a`.
   - `LICENSE-vtts.txt` and `NOTICE-vtts.txt` (copies of `lib/vtts/LICENSE`
     and `lib/vtts/NOTICE`), `cmudict.txt` (a copy of
     `licenses/cmudict.txt`), a `README.txt` that lists the files, labels the
     voices as AI-generated and names their licenses, and `SHA256SUMS` for
     `voices/`.

Check for Updates on the device only sees full releases, so a pre-release
reaches only people who install it themselves.

**Metalio E-Ink 4 Plus betas** are made from the `feat/metalio-eink4-plus`
branch. The tag is `plus-<version>`, with the version from that branch's
`platformio.ini`. Publish it as a pre-release with `--latest=false` (the
release workflow refuses anything else) and `--target feat/metalio-eink4-plus`.
The workflow attaches the firmware, the full image and `LICENSE`; attach the
voices zip by hand. Afterwards check that `releases/latest` is still the E-Ink 4
release, also after promoting or editing a beta.

## License

- CrossPoint's original code uses the MIT license in [LICENSE](LICENSE).
- The combined firmware is GPLv3, because it includes wolfSSL.
- The audiobook player uses [minimp3](https://github.com/lieff/minimp3)
  (CC0-1.0), [FAAD2](https://github.com/knik0/faad2) (GPL-2.0-or-later) and
  [Sonic](https://github.com/waywardgeek/sonic) (Apache-2.0).
- Read aloud uses [vtts](https://github.com/tuanpmt/vtts) (Apache-2.0). The
  voice files in the voices download are Apache-2.0. Their English word list
  comes from the [CMU Pronouncing Dictionary](https://github.com/cmusphinx/cmudict)
  (BSD-2-Clause, see [licenses/cmudict.txt](licenses/cmudict.txt)).

- The Metalio E-Ink 4 Plus firmware also links [EPDiy](https://github.com/Free-Ink/epdiy)
  (LGPL-3.0), whose S31 port includes code from the vendor firmware
  [CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus) (MIT).

[licenses/README.md](licenses/README.md) lists all third-party code and
explains how to get the source for a release.

## Credits

- The [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader)
  contributors, who wrote the reader that EchoPoint is built on. CrossPoint
  funds its contributors through
  [royalty.dev](https://app.royalty.dev/crosspoint-reader/crosspoint-reader).
- The [FreeInk SDK](https://github.com/Free-Ink/freeink-sdk), for the Metalio
  E-Ink 4 and E-Ink 4 Plus board support and shared UI.
- [EPDiy](https://github.com/vroland/epdiy) by Valentin Roland and its
  contributors, and the Metalio E-Ink 4 Plus vendor firmware
  ([CloudZao/Metalio-E-INK4-Plus](https://github.com/CloudZao/Metalio-E-INK4-Plus)),
  for the Plus panel driver.
- [minimp3](https://github.com/lieff/minimp3) by lieff (MP3 decoding).
- [FAAD2](https://github.com/knik0/faad2) (AAC decoding). Code from FAAD2 is
  copyright (c) Nero AG, www.nero.com.
- [Sonic](https://github.com/waywardgeek/sonic) by Bill Cox (speed change
  without pitch change).
- [vtts](https://github.com/tuanpmt/vtts) by tuanpmt (the text-to-speech
  engine and the voices).
- The [CMU Pronouncing Dictionary](https://github.com/cmusphinx/cmudict)
  (English pronunciations).
