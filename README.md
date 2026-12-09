<h1 align="center"><img src="docs/images/echopoint/banner.svg" alt="EchoPoint: read and listen on the Metalio E-Ink 4 Plus and E-Ink 4, with read aloud using on-device voices, book narration (EPUB 3 Media Overlays), an audiobook player, Bluetooth headphones, a USB-C DAC on the Plus, and games" width="100%"></h1>

<p align="center">
  <b>Read and listen on the Metalio E-Ink 4 Plus and the Metalio E-Ink 4.</b><br>
  The CrossPoint e-book reader, with books read aloud by voices that run on the
  device, books' own narration, an audiobook player and five games.
</p>

<p align="center">
  <a href="https://github.com/hva-org/echopoint/releases/latest"><img src="https://img.shields.io/github/v/release/hva-org/echopoint?label=release" alt="Latest release"></a>
  <a href="https://github.com/hva-org/echopoint/actions/workflows/ci.yml?query=branch%3Amain"><img src="https://img.shields.io/github/actions/workflow/status/hva-org/echopoint/ci.yml?branch=main&label=CI%20%28build%29" alt="CI (build)"></a>
  <a href="licenses/README.md"><img src="https://img.shields.io/badge/license-GPL--3.0-blue" alt="License: GPL-3.0"></a>
</p>

<p align="center">
  <a href="https://github.com/hva-org/echopoint/releases/latest"><b>Download</b></a> ·
  <a href="#install">Install</a> ·
  <a href="#whats-new-in-240">What's new</a> ·
  <a href="USER_GUIDE.md">User Guide</a>
</p>

<table>
  <tr>
    <td align="center" width="33%"><a href="#read-aloud"><img src="docs/images/echopoint/screens/read-aloud.png" alt="Illustration of read aloud: the control center over a book page shows the Read Aloud card playing at 1x, with previous paragraph, pause and next paragraph buttons, the volume row and the quick settings; on the page below, the sentence being spoken is underlined." width="220"></a><br><sub><b>Read aloud</b></sub></td>
    <td align="center" width="33%"><a href="#book-narration"><img src="docs/images/echopoint/screens/narration.png" alt="Illustration of the Book narration panel while a book's own recording plays: status Playing, Pause and Stop, Audio Output, the narration format (EPUB 3 Media Overlay), its length, audio files and narrated chapters, and the narration's own Speed (1x) and Highlight (Underline)." width="220"></a><br><sub><b>Book narration</b></sub></td>
    <td align="center" width="33%"><a href="#audiobook-player"><img src="docs/images/echopoint/screens/player.png" alt="Illustration of the audiobook player playing chapter 3 of Pride and Prejudice: a chapter slider with 12 minutes played and 20 left, previous chapter, back 30 seconds, pause, forward 30 seconds and next chapter buttons, the speed (1x), chapter list and output buttons, and a volume slider at 60%." width="220"></a><br><sub><b>Audiobook player</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="33%"><a href="#control-center"><img src="docs/images/echopoint/screens/control-center.png" alt="Illustration of the control center pulled down over a book page: the Pride and Prejudice audiobook card playing chapter 3, a chapter slider, play, pause and skip buttons, a volume row with an output button, and the quick settings." width="220"></a><br><sub><b>Control center</b></sub></td>
    <td align="center" width="33%"><a href="#speaker-headphones-and-usb-c-dac"><img src="docs/images/echopoint/screens/bt-headphones.png" alt="Illustration of the Audio Output screen: Sound Plays On set to My Headset, the Bluetooth Headphones switch on, My Headset connected, Pair New Headphones, Test Sound, Module Log, and a note that the Bluetooth page turner is a separate switch in Settings, Connectivity." width="220"></a><br><sub><b>Audio output</b></sub></td>
    <td align="center" width="33%"><a href="#games"><img src="docs/images/echopoint/screens/games.png" alt="Illustration of Sudoku: a Medium puzzle in progress with bold given digits, the player's digits and pencil notes, one selected cell shaded, a keypad with 1 to 9 and Erase, and New and Notes buttons." width="220"></a><br><sub><b>Games</b></sub></td>
  </tr>
</table>
<p align="center"><sub>Illustrations drawn from the firmware's layout code and English strings (Metalio E-Ink 4 layout), not device screenshots: the elements and labels match the device; fonts and gray shading differ slightly.</sub></p>

EchoPoint is an unofficial fork of
[CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader),
the open-source e-reader firmware. It runs on two devices:

- the **Metalio E-Ink 4 Plus** (ESP32-S31, 4.7" panel);
- the **Metalio E-Ink 4** (ESP32-S3, 16 MB flash, 8 MB PSRAM).

CrossPoint focuses on reading and leaves other features to forks
(see [SCOPE.md](SCOPE.md)). EchoPoint adds audio, text-to-speech and games for
these two devices. Its only other changes are the display and update fixes
listed in [Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus). It is not
affiliated with CrossPoint, Xteink or Metalio. The menus on the device still
say "CrossPoint".

## What's new in 2.4.0

- **USB-C DAC on the Plus**: plug a USB-C audio adapter with its own DAC into
  the Plus and choose it as the place where sound plays, beside the speaker
  and Bluetooth headphones. Audiobooks, read aloud and book narration all play
  through it, as 48 kHz stereo.
- **One panel for each way to read aloud**: the reader menu has **Read Aloud**
  (a voice on the device) and **Book narration** (the book's own recording).
  Each panel has Start, Pause and Stop, the output, and its own speed and
  highlight. Start asks first when an audiobook or the other kind of reading
  holds the speaker.
- **One audio card** in the control center: it shows what is playing, with
  its controls.
- **Audio Output screen**: one place chooses where sound plays, with a switch
  for Bluetooth headphones. Nothing switches the output by itself: if
  headphones drop out, playback pauses until you press Play.
- **Read aloud keeps speaking** when the page cannot keep up. The page catches
  up with the sentence being read instead of pausing the voice.
- **Book narration plays 3 dB louder.**
- **Audiobooks keep their place** when it cannot be reached (for example,
  after a file was shortened), and say so instead of saving over it.
- **On the Plus**:
  - small screen changes (menus, the keyboard, the read-aloud highlight) draw
    with a short black-and-white update;
  - the ink bleed of earlier releases
    ([#5](https://github.com/hva-org/echopoint/issues/5)) did not show in
    tests on 2026-12-09.
- **From CrossPoint**: in EPUB books, page turns pressed while the screen
  draws are kept (up to four), a keypad for **Go to %**, books' `text-transform` styles
  (uppercase, lowercase, capitalize) and small caps on a first line, the
  dictionary finds capitalized Greek, Cyrillic and accented words, and the
  plugin picker shows installed versions.

## Read aloud

<img src="docs/images/echopoint/screens/read-aloud.png" align="right" width="200" alt="Illustration of read aloud: the control center over a book page shows the Read Aloud card playing at 1x, with previous paragraph, pause and next paragraph buttons, the volume row and the quick settings; on the page below, the sentence being spoken is underlined.">

EPUB books are read aloud with text-to-speech that runs on the device
([vtts](https://github.com/tuanpmt/vtts)). Nothing is sent to the internet.

- Voices for English, Vietnamese, and Vietnamese with English words, each in a
  small (S) and a larger (M) size. **Auto** picks the voice from the book's
  language.
- Reading starts at the page you are on and goes a sentence at a time. The
  sentence being spoken is underlined (or shaded), and the page turns when the
  speech reaches the next one.
- Turning pages yourself only moves the view: reading goes on, and **Go to
  Reading Position** brings you back.
- Reading continues while the reader menu or the control center is open;
  leaving the book stops it.
- Speed from 0.75× to 2×. Play, pause, previous and next paragraph, and stop
  are in the control center.
- The voices are AI-generated (vtts models), not recordings of real people.

<br clear="right">

## Book narration

<img src="docs/images/echopoint/screens/narration.png" align="right" width="200" alt="Illustration of the Book narration panel while a book's own recording plays: status Playing, Pause and Stop, Audio Output, the narration format (EPUB 3 Media Overlay), its length, audio files and narrated chapters, and the narration's own Speed (1x) and Highlight (Underline).">

A book with its own narration (EPUB 3 Media Overlays with MP3, M4A or M4B
audio) plays that recording from its **Book narration** panel. The text being
read is highlighted and the pages turn with the narration, as with read
aloud. The panel has its own speed and highlight style, and a voice can still
read the same book from the **Read Aloud** panel.

<br clear="right">

## Audiobook player

<img src="docs/images/echopoint/screens/player.png" align="right" width="200" alt="Illustration of the audiobook player playing chapter 3 of Pride and Prejudice: a chapter slider with 12 minutes played and 20 left, previous chapter, back 30 seconds, pause, forward 30 seconds and next chapter buttons, the speed (1x), chapter list and output buttons, and a volume slider at 60%.">

The player opens `.mp3`, `.m4b` and `.m4a` files (MP3, AAC-LC and HE-AAC; mono
or stereo).

- A folder of MP3 files is one book. Its files play in name order, with
  numbers sorted by value ("Part 2" before "Part 10"), and each file is a
  chapter. An M4B or M4A file uses the chapters stored in it.
- Play and pause, 30-second skips, previous and next chapter, a chapter list,
  and a slider to move within the current chapter.
- Speed from 0.75× to 2× in steps of 0.25×, without changing the pitch.
- Volume slider and the device's volume keys.
- Each book remembers its position.
- The book keeps playing while you read or browse. The device stays awake
  while a book plays. After three hours without input, the book pauses so the
  device can sleep.

<br clear="right">

## Control center

<img src="docs/images/echopoint/screens/control-center.png" align="right" width="200" alt="Illustration of the control center pulled down over a book page: the Pride and Prejudice audiobook card playing chapter 3, a chapter slider, play, pause and skip buttons, a volume row with an output button, and the quick settings.">

Swipe down from the top edge for one audio card:

- read aloud shows while it reads;
- otherwise an open audiobook's card shows, also when it is paused;
- with neither, an open EPUB book shows the read-aloud card, and other screens
  show the audiobook card.

The card shows what is playing and has its play, pause and skip buttons below
it. You can also move in the chapter, change the volume and open the output
settings. While an audiobook is open, start read aloud from the reader menu,
which asks first.

**Power button**: set a short click or a double click to play or pause the
open book, or reading aloud, from any screen.

<br clear="right">

## Speaker, headphones and USB-C DAC

<img src="docs/images/echopoint/screens/bt-headphones.png" align="right" width="200" alt="Illustration of the Audio Output screen: Sound Plays On set to My Headset, the Bluetooth Headphones switch on, My Headset connected, Pair New Headphones, Test Sound, Module Log, and a note that the Bluetooth page turner is a separate switch in Settings, Connectivity.">

Sound plays on one of these, chosen with **Sound Plays On** on the Audio
Output screen (**Settings → Connectivity → Audio Output**):

- **Speaker**, through the board's audio module.
- **Bluetooth headphones**: turn on **Bluetooth Headphones**, pair a set, then
  choose it. If the headphones drop out, playback pauses until you press Play.
- **USB-C DAC** (Metalio E-Ink 4 Plus only): a USB-C to 3.5 mm adapter with
  its own DAC chip. Plug it in first (and unplug any charger), then choose it:
  choosing it starts USB-C at once. Unplugging it pauses playback, and you
  press Play after plugging it back in.

Only that screen changes the output. The output buttons in the player and the
control center show its state and open it.

Audio is 16 kHz mono, which suits speech more than music. Which headphones
work depends on the board's Bluetooth audio module. A USB-C DAC gets the same
audio as 48 kHz stereo.

<br clear="right">

### How the audio gets out

![On both devices EchoPoint sends audiobook, book narration and read-aloud audio as 16 kHz mono over I2S to the board's Bluetooth audio module, which plays it on the speaker or sends it to Bluetooth headphones, and controls the module over a UART; the Plus can instead send the audio as 48 kHz stereo over USB-C to a USB Audio Class 2 DAC.](docs/images/echopoint/audio-path.svg)

The speaker and the headphones both go through the board's Bluetooth audio
module. EchoPoint sends it commands over a UART (UART2 on the E-Ink 4, UART1
on the Plus) to choose the output and to pair headphones, and streams the
audio to it over I2S.

The Plus has a third path that does not use the module. With a USB-C DAC
chosen, the Plus acts as the USB host and sends the audio, converted to 48 kHz
stereo, straight to the dongle over USB-C. The volume control is software; the
DAC's own volume is not used. Things to know:

- **Supported dongles**: USB Audio Class 2 DACs that connect at high speed and
  take 16-bit stereo at 48 kHz. Only the Moondrop FreeDSP Mini has been
  tested. USB Audio Class 1 and full-speed-only dongles are refused as not
  supported. A passive USB-C to 3.5 mm adapter, without a DAC chip, cannot
  work: the Plus has no analog audio on its USB-C port.
- **Power**: the reader powers the port (5 V from the battery) only while a
  USB-C session runs. It turns it off 30 seconds after sound stops (a paused
  book counts as stopped), at once when no DAC is found, and at once when you
  choose another output. Play powers it again, with a delay of about 1 second.
- **While a session runs**: the port is in host mode, so the reader does not
  charge, and USB Drive and the USB serial console are unavailable. Unplug any
  charger or computer first; with one connected, the reader refuses to start
  USB-C and says to unplug it. After you use USB Drive, turn the reader off and
  on before you use the DAC.
- **Choosing it**: nothing is automatic. Plugging a DAC in does not select it,
  and unplugging it never falls back to the speaker.

The USB host code, [`lib/EspUsbHost`](lib/EspUsbHost/README.md), is built only
for the Plus.

## Games

<img src="docs/images/echopoint/screens/games.png" align="right" width="200" alt="Illustration of Sudoku: a Medium puzzle in progress with bold given digits, the player's digits and pencil notes, one selected cell shaded, a keypad with 1 to 9 and Erase, and New and Notes buttons.">

Sudoku, Minesweeper, 2048, Solitaire and Nonogram, played by touch and saved
when you leave them.

<br clear="right">

## Everything from CrossPoint

EchoPoint keeps the CrossPoint reader. On both devices this includes:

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
[latest release](https://github.com/hva-org/echopoint/releases/latest). Each
release has both devices, each with a firmware file
`echopoint-<version>-<device>.bin` and a license file `LICENSE-<device>`, where
`<device>` is `metalio_eink4_plus` or `metalio_eink4` (for example
`echopoint-2.4.0-echo.1-metalio_eink4_plus.bin`). The Plus also has a full
flash image for the first install over USB; see
[Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus). Each release also has the
read-aloud voices, `echopoint-voices-<version>.zip`.

**If the device already runs EchoPoint or CrossPoint** (a version with
**SD Card Firmware Update**):

1. Copy your device's firmware file (not the `-full.bin` image) to the SD card.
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
the newest full release from this repository, the file for the device's own
model. It does not offer pre-releases; install those from the SD card. On the
Plus, it finds releases from 2.3.0-echo.1 on; this has not been tried on a Plus
yet, and the SD card update is the tested way.

**First install from the stock Metalio firmware**: there is no web installer.
On the E-Ink 4, build the release and flash it over USB with PlatformIO; see
[Build from source](#build-from-source). This repository does not document a
way back to the E-Ink 4's stock firmware. On the Plus, flash the full image;
see [Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus).

## Using audiobooks

1. Copy your books to the SD card, for example with USB Drive mode or the file
   transfer web page. Give each MP3 book its own folder. An M4B or M4A file is
   a book on its own, wherever it is.
2. Open **Browse Files** and select a book file. The player opens and starts
   playing. A book you played before continues where it stopped.
3. In the player, the large round button plays or pauses. **Confirm** also
   plays or pauses, and **Up**/**Down** change the volume. **Back** leaves the
   player; the book keeps playing.
4. To use headphones, open **Settings → Connectivity → Audio Output**, turn on
   **Bluetooth Headphones** and choose **Pair New Headphones**. Select your
   headphones; once they connect, they are saved and the screen asks whether to
   use them now.
5. To go back to the speaker, choose **Sound Plays On** on that screen. The
   output button in the control center opens it.

See [Audiobooks in the User Guide](USER_GUIDE.md#39-audiobooks-echopoint) for
the details.

## Using read aloud

1. Copy the `voices` folder to the SD card (see [Install](#install)).
2. Open an EPUB book and open the reader menu (**Confirm**, or tap the middle
   of the page). Choose **Read Aloud** to open its panel.
3. Choose **Start**. The panel closes, the voice loads in a few seconds and
   reading starts at the page shown. The first time, the firmware also copies
   the English word list into its flash memory, which takes about 20 seconds.
   The same panel then has **Pause** or **Resume**, and **Stop**.
4. Swipe down from the top edge for the control center: previous paragraph,
   play/pause, next paragraph, and **×** to stop reading. The volume slider is
   below.
5. The Read Aloud panel also has the voice, the voice size (S starts faster, M
   sounds better), the speed and the highlight style. The **Book narration**
   panel plays a book's own recording, with its own speed and highlight.

If book narration says there is not enough memory right after you open a
chapter, wait a few seconds and start it again. The reader lays out a chapter
the first time you open it (and again after a firmware update or a change of
font or margins), and that work needs memory until it is done.

See [Read Aloud in the User Guide](USER_GUIDE.md#310-read-aloud-echopoint) for
the details.

## Metalio E-Ink 4 Plus

EchoPoint runs on the Metalio E-Ink 4 Plus (ESP32-S31, 4.7" panel), with the
reader, audiobooks, the speaker, Bluetooth headphones, a USB-C DAC (see
[How the audio gets out](#how-the-audio-gets-out)), read aloud and the games.
It builds on CrossPoint's own Plus support
([crosspoint-reader#4277](https://github.com/crosspoint-reader/crosspoint-reader/pull/4277)),
which is not released upstream yet, and on an SDK fork,
[hva-org/freeink-sdk](https://github.com/hva-org/freeink-sdk) (branch
`echopoint/metalio-eink4-plus`), until the SDK takes the Plus
([freeink-sdk#262](https://github.com/Free-Ink/freeink-sdk/pull/262)). The
E-Ink 4 build uses both as well.

The SDK fork carries three EchoPoint changes:

- it keeps the E-Ink 4's UI at scale 1.0, which upstream has not taken yet;
- on the Plus, it powers the panel off after every frame instead of holding
  it on for 1 s ([#5](https://github.com/hva-org/echopoint/issues/5));
- on the Plus, it runs the display worker task (`epdiy_pass`) on core 1 with
  its stack in PSRAM. Upstream runs it on core 0, beside the audio tasks,
  with its stack in internal RAM. In tests on 2026-12-09, typing while read
  aloud spoke then made the task watchdog restart the device, and the stack
  took internal RAM that book narration needs.

Leave the fork only when upstream has #262 and all three changes. In the app, for the same
reasons, the SD-card and online firmware updates let each progress frame on
the Plus finish before the next flash write (#5), and the Plus's USB poll task
keeps its stack in PSRAM.

Each release has, for the Plus:
- `echopoint-<version>-metalio_eink4_plus-full.bin`: the full flash image for
  the first install over USB;
- `echopoint-<version>-metalio_eink4_plus.bin`: the firmware alone, for
  updates;
- `LICENSE-metalio_eink4_plus` and the read-aloud voices.

Before 2.3.0-echo.1, the Plus had separate beta pre-releases whose tags start
with `plus-` (the last is `plus-2.2.0-echo.3`).

**First install** (over USB, from the stock or any other non-EchoPoint
firmware; it replaces the firmware and the partition table):

1. Install `esptool` 5.4 or newer (`pip install esptool`). esptool 5.4.0 has
   written these images to a device at their own offsets; the single
   full-image command below has not been run on a device yet.
2. Connect the device by USB. Back up the whole flash first:
   `esptool --chip esp32s31 read-flash 0 0x1000000 metalio-plus-backup.bin`.
   Keep this file: it is the only way back to the previous firmware.
3. Flash the full image:
   `esptool --chip esp32s31 write-flash 0x0 echopoint-<version>-metalio_eink4_plus-full.bin`.
   It also erases the device's settings memory (NVS): the key that protected
   books are tied to and the BLE page-turner pairings. Settings and Wi-Fi
   networks are on the SD card and stay. Use it once, for the first install,
   and update later releases as below.
4. Copy the `voices` folder to the SD card for read aloud (see [Install](#install)).

**Updates**: **Settings → System → Check for Updates** finds releases from
2.3.0-echo.1 on (not yet tried on a Plus). Or copy the new
`echopoint-<version>-metalio_eink4_plus.bin` to the SD card and use
**Settings → System → SD Card Firmware Update**. If a later release changes
the partition table, its notes will say so and ask for another USB install.

**Notes**:
- Full refreshes and the sleep screen redraw in one pass, without the triple
  black-and-white flash. Each time a menu, the toolbar or another screen
  follows a book page, the panel flashes black and white once. This removes
  the page's ink so it leaves no ghost.
- The frontlight uses its full range: the same brightness setting is much
  brighter than in the betas before `plus-2.2.0-echo.2`. Lower it after
  updating from one of them.

## Build from source

Set up the toolchain first; see
[Getting Started](docs/contributing/getting-started.md). EchoPoint builds with
pioarduino Core 6.2.0 (the PlatformIO fork that Getting Started installs). Then build a release and flash it over USB (replace
`2.4.0-echo.1` with the release you want), running only the `pio run` line for
your device:

```sh
git clone --recursive https://github.com/hva-org/echopoint.git
cd echopoint
git checkout 2.4.0-echo.1
git submodule sync --recursive
git submodule update --init --recursive
pio run -e metalio_eink4_plus-audiobook-gh_release -t upload   # Metalio E-Ink 4 Plus
pio run -e metalio_eink4-audiobook-gh_release -t upload        # Metalio E-Ink 4
```

On a Plus that still runs the stock firmware, back up the flash first (step 2
in [Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus)).

`git submodule sync` makes the SDK follow the address in the release you
checked out: from 2.3.0-echo.1 that is the SDK fork. This gives the same
firmware as the release file, so **Check for Updates** offers the next full
release. For development, build `metalio_eink4_plus-audiobook-tts` or
`metalio_eink4-audiobook-tts` (or `metalio_eink4-audiobook`, without read
aloud) instead: it adds debug logging and reports a `-dev-<branch>-<sha>`
version.

## Releases

EchoPoint has one branch, `main`, for both devices. Changes reach it through
pull requests; CI builds every pull request and every push to `main` on
GitHub's runners. The old `develop` and `feat/metalio-eink4-plus` branches are
kept as they were but no longer used.

How a release is made:

1. Set the version in `platformio.ini`, section `[crosspoint]`. The format is
   `<version>-echo.<n>`, for example `2.4.0-echo.1`. Up to 2.0.0-echo.2 the
   version was the CrossPoint release EchoPoint builds on; from 2.1.0-echo.1
   EchoPoint raises it for its own feature releases. `<n>` counts the builds
   of one version.
2. Publish a GitHub release on `main` whose tag is exactly that version,
   without a `v`, first as a pre-release. Every Latest release reaches both
   devices through **Check for Updates**, so mark it Latest (`gh release edit
   <version> --prerelease=false --latest`) only after the workflow has attached
   the files and the build has been tested on both devices.
3. The [release workflow](.github/workflows/release.yml) builds both devices
   and attaches, per device, `echopoint-<version>-<device>.bin` and
   `LICENSE-<device>`, and for the Plus also
   `echopoint-<version>-metalio_eink4_plus-full.bin`.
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

Up to `plus-2.2.0-echo.3` the Plus had its own beta line on the
`feat/metalio-eink4-plus` branch, with `plus-<version>` pre-releases. The
release workflow now refuses any tag that is not the `platformio.ini` version.

## Upstream sync

EchoPoint follows CrossPoint's `develop` branch and the SDK commit it pins.
CrossPoint's Plus support
([crosspoint-reader#4277](https://github.com/crosspoint-reader/crosspoint-reader/pull/4277))
and the SDK's Plus support
([freeink-sdk#262](https://github.com/Free-Ink/freeink-sdk/pull/262)) are not
merged yet, so EchoPoint carries both. EchoPoint takes upstream's code as it
is and files no reports upstream. A sync has these steps.

Once, add the upstream remotes:

```sh
git remote add upstream https://github.com/crosspoint-reader/crosspoint-reader.git
git -C freeink-sdk remote add upstream https://github.com/Free-Ink/freeink-sdk.git
```

1. **SDK.** In the app folder, run `git fetch --multiple origin upstream` and
   find the SDK commit that upstream `develop` pins:
   `git ls-tree upstream/develop freeink-sdk`. In `freeink-sdk/`, run
   `git fetch --multiple origin upstream`, branch from
   `origin/echopoint/metalio-eink4-plus`, and merge that commit. Then merge
   the SDK commit that #4277 pins (in the app folder,
   `git fetch upstream pull/4277/head`, then `git ls-tree FETCH_HEAD freeink-sdk`).
   It is on #262's branch, `feat/metalio-eink4-plus-s31`. Keep #262 and the
   fork's three changes (see [Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus));
   otherwise take upstream's code. `run_epdiy_sleep.py` fails if a merge
   brings the 1 s hold back or moves the display worker off core 1 or out of
   PSRAM. If the two upstream commits
   conflict with each other outside these changes, resolve them the way
   #262's own merges of `main` do. Run the host tests in `test/host` of each
   SDK library the merge changed. Push the branch to `hva-org/freeink-sdk`
   before the app points at it.
2. **App.** Branch from `origin/main`, merge `upstream/develop`, and set
   `freeink-sdk` to the SDK merge commit. If #4277 has new commits, merge them
   too (`git fetch upstream pull/4277/head`, then `git merge FETCH_HEAD`).
   When #4277 already contains `develop`
   (`git merge-base --is-ancestor upstream/develop FETCH_HEAD`), merging #4277
   alone gives the same result. In conflicts, take upstream's behavior, and
   keep every commit that `git log --no-merges upstream/develop..origin/main`
   lists: mainly the Plus code from #4277, EchoPoint's audiobooks, read aloud,
   games, README, licence notes, version and release files, the Plus
   update-progress fix for [#5](https://github.com/hva-org/echopoint/issues/5)
   and the Plus USB poll task's PSRAM stack.
3. **Overlaps.** Git reports only lines that conflict. Also look for changes
   in `develop` that break #4277 code without a conflict, such as deleted
   source files or new build flags, and fix them in the sync. EchoPoint keeps
   `Ubuntu-Regular.ttf` and `Ubuntu-Bold.ttf`, which `develop` deleted,
   because #4277's font script still reads them: delete them when it no
   longer does.
4. **Envs.** EchoPoint's envs in `platformio.ini` copy the `build_flags` of
   `metalio_eink4` (from `develop`) and `metalio_eink4_plus` (from #4277), and
   the `lib_ignore` of `[base]`: compare them after the merge.
5. **Checks.** Build `metalio_eink4_plus-audiobook-gh_release` and
   `metalio_eink4-audiobook-gh_release`, run the host tests
   (`pio run -t unit-tests`), and test on both devices. On the Plus, start
   book narration: an upstream task that takes internal RAM can push it under
   its memory floor, and no host test catches that. Then open a pull
   request into `main` and, when CI passes, merge it with a merge commit. Never
   squash or rebase it: that drops upstream's commits from `main`, and the next
   sync repeats the same conflicts.
6. **Fork branch.** Move `echopoint/metalio-eink4-plus` to the SDK merge commit
   (a fast-forward, or a merge if the branch moved) and push it. Never rebase
   or force-push this branch, and keep the fork: each release's license file
   links its SDK commit there.

When upstream merges #4277 or #262, its version of the Plus code may differ
from the copy EchoPoint carries. Expect conflicts in the Plus files, and take
upstream's version, except EchoPoint's changes listed in
[Metalio E-Ink 4 Plus](#metalio-e-ink-4-plus) until upstream has them. Point
`.gitmodules` back to `Free-Ink/freeink-sdk`, with `branch = main`, only when
the upstream SDK has the Plus support and the fork's three changes.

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
