# CrossPoint User Guide

Welcome to the **CrossPoint** firmware. This guide outlines the hardware controls, navigation, and reading features of the device.

> [!NOTE]
> EchoPoint uses this CrossPoint guide. Its additions are in [3.9 Audiobooks](#39-audiobooks-echopoint), [3.10 Read Aloud](#310-read-aloud-echopoint) and [3.11 Games](#311-games-echopoint). The device menus still say CrossPoint, and some sections describe other devices.

- [CrossPoint User Guide](#crosspoint-user-guide)
  - [1. Hardware Overview](#1-hardware-overview)
    - [Button Layout](#button-layout)
    - [Taking a Screenshot](#taking-a-screenshot)
    - [Control Center and Frontlight](#control-center-and-frontlight)
  - [2. Power \& Startup](#2-power--startup)
    - [Power On / Off](#power-on--off)
    - [First Launch](#first-launch)
  - [3. Screens](#3-screens)
    - [3.1 Home Screen](#31-home-screen)
    - [3.2 Reading Mode](#32-reading-mode)
    - [3.3 Browse Files Screen](#33-browse-files-screen)
    - [3.4 Library Screen](#34-library-screen)
    - [3.5 File Transfer Screen](#35-file-transfer-screen)
    - [3.5.1 Calibre Wireless Transfers](#351-calibre-wireless-transfers)
      - [Installing the Plugin in Calibre](#installing-the-plugin-in-calibre)
      - [Configuring the CrossPoint Plugin in Calibre](#configuring-the-crosspoint-plugin-in-calibre)
      - [Uploading Books](#uploading-books)
      - [Removing a Book](#removing-a-book)
    - [3.6 Settings](#36-settings)
      - [3.6.1 Display](#361-display)
      - [3.6.2 Reader](#362-reader)
      - [3.6.3 Controls](#363-controls)
      - [3.6.4 System](#364-system)
      - [3.6.5 OPDS Servers (Multiple Libraries)](#365-opds-servers-multiple-libraries)
      - [3.6.6 Web Settings (Wi-Fi + OPDS)](#366-web-settings-wi-fi--opds)
      - [3.6.7 KOReader Sync Quick Setup](#367-koreader-sync-quick-setup)
        - [Option A: CrossPoint Sync Server (`sync.crosspointreader.com`, default)](#option-a-crosspoint-sync-server-synccrosspointreadercom-default)
        - [Option B: Legacy Public KOReader Server (`sync.koreader.rocks`)](#option-b-legacy-public-koreader-server-synckoreaderrocks)
        - [Option C: Self-Hosted Server (Docker Compose)](#option-c-self-hosted-server-docker-compose)
        - [Syncing While Reading](#syncing-while-reading)
    - [3.7 Sleep Screen](#37-sleep-screen)
      - [Cover settings](#cover-settings)
      - [Custom images](#custom-images)
    - [3.8 Custom Fonts (SD Card)](#38-custom-fonts-sd-card)
    - [3.9 Audiobooks (EchoPoint)](#39-audiobooks-echopoint)
    - [3.10 Read Aloud (EchoPoint)](#310-read-aloud-echopoint)
    - [3.11 Games (EchoPoint)](#311-games-echopoint)
  - [4. Reading Mode](#4-reading-mode)
    - [Page Turning](#page-turning)
    - [Chapter Navigation](#chapter-navigation)
    - [Auto Page Turn](#auto-page-turn)
    - [Tilt Page Turn (X3 only)](#tilt-page-turn-x3-only)
    - [Links and footnotes](#links-and-footnotes)
    - [Dictionary Lookup](#dictionary-lookup)
    - [System Navigation](#system-navigation)
    - [Supported Languages](#supported-languages)
  - [5. Reader Menu](#5-reader-menu)
    - [5.1 Chapter Selection](#51-chapter-selection)
    - [5.2 Bookmarks](#52-bookmarks)
    - [5.3 Clippings and Highlights](#53-clippings-and-highlights)
  - [6. Current Limitations \& Roadmap](#6-current-limitations--roadmap)
  - [7. Troubleshooting Issues \& Escaping Bootloop](#7-troubleshooting-issues--escaping-bootloop)

## 1. Hardware Overview

The device utilises the standard buttons on the Xteink X4 (in the same layout as the manufacturer firmware, by default):

### Button Layout

| Location        | Buttons                                              |
| --------------- | ---------------------------------------------------- |
| **Bottom Edge** | **Back**, **Confirm**, **Left**, **Right**           |
| **Right Side**  | **Power**, **Side Up**, **Side Down**, **Reset** |

Button layout can be customized in the **[Controls Settings](#363-controls)**.

### Taking a Screenshot

When the Power button and the lower side button (Side Down) are pressed at the same time, it will take a screenshot and save it in the folder `screenshots/`.

Alternatively, while reading a book, press the **Confirm** button to open the reader menu and select **Take screenshot**.

### Control Center and Frontlight

The Control Center is available on all touch devices. Devices with a frontlight also show light controls. The X4 Pro has adjustable brightness and warmth; the Paper Mono has adjustable brightness only.

* **Open the panel:** Swipe down from the top edge of the screen, from almost any screen (Home, Browse Files, Reading Mode, etc.). You can also tap the status bar on Home, Browse Files, or Settings. On devices with a frontlight, drag the brightness slider (and the warmth slider, where available) to adjust the light live, or tap the sun icon to turn it on or off.
* **Quick controls:** The panel has one row of icons: moon for night mode, circular arrows to refresh the screen, an underlined **T** to cycle reading direction, and the Settings Controls pointer to toggle reader touch controls. On builds with Bluetooth support, a fifth button enables or disables the Bluetooth page turner. Its crossed-out icon means disabled. The **T** rotates with the selected direction. A filled toggle means enabled; an outlined toggle means disabled. Refresh and direction always have outlines. Turning reader touch controls off leaves the panel usable. It also stops a center tap from opening the reader menu; swipe down from the top edge to turn touch controls back on. Bluetooth reconnection follows the normal rules after you close the panel; enabling it does not pair a new remote.
* **Quick toggle:** On devices with a frontlight, set **Settings → Controls → Power button → Double click** to **Frontlight** (the default on X4 Pro and EEGO A4), then double-click the **Power** button to turn the frontlight on or off instantly, without opening the panel.

> [!NOTE]
> Frontlight brightness and warmth are intentionally not listed in **[Display Settings](#361-display)** — the swipe panel is the only place to adjust them. The on/off state can also be toggled with the Power-button double-click above.

If the frontlight doesn't come back on after the device wakes from sleep, check **Restore Light on Wake** in **[Display Settings](#361-display)** (on by default). Turning it off is intentional if you'd rather have the light stay off on wake and switch it on yourself each time — but it's easy to forget you changed it.

---

## 2. Power & Startup

### Power On / Off

To turn the device on or off, **press and hold the Power button for approximately half a second**.
In the **[Controls Settings](#363-controls)** you can configure the power button to turn the device off with a short press instead of a long one.

To reboot the device (for example after a firmware update or if it's frozen), press and release the Reset button, and then quickly press and hold the Power button for a few seconds.

### First Launch

Upon turning the device on for the first time, you will be placed on the **[Home](#31-home-screen)** screen.

> [!NOTE]
> On subsequent restarts, the firmware will automatically reopen the last book you were reading.

---

## 3. Screens

### 3.1 Home Screen

The Home screen is the main entry point to the firmware. From here you can navigate to **[Reading Mode](#4-reading-mode)** with the most recently read book, **[Browse Files](#33-browse-files-screen)**, the **[Library](#34-library-screen)**, **[File Transfer](#35-file-transfer-screen)**, or **[Settings](#36-settings)**.

When saved reading progress is available, Lyra shows the percentage and a progress bar below the book title and author.

### 3.2 Reading Mode

See [Reading Mode](#4-reading-mode) below for more information.

### 3.3 Browse Files Screen

The Browse Files screen acts as a file and folder browser. The full path to the current directory is shown at the top of the screen. File extensions are displayed alongside each filename (turn off **Show File Extensions** in **Settings → System** to give names the full row; files that differ only by extension, such as `book.epub` and `book.xtc`, then look alike), and directories are shown with brackets (e.g. `[folder-name]`). Hidden directories (those beginning with `.`) are also visible.

* **Navigate List:** Use **Left** (or **Side Up**), or **Right** (or **Side Down**) to move the selection cursor up and down through folders and books. You can also long-press these buttons to scroll a full page up or down.
* **Open Selection:** Press **Confirm** to open a folder or start reading a selected book. Selecting a `.bmp` file will open the image viewer.
* **Delete Files or Folders:** Hold and release **Confirm** to delete the selected file or folder. You will be given an option to either confirm or cancel. Multiple files can be selected for deletion in a single operation.
* **Rename or Move:** Files can be renamed or moved to a different folder from within the browse screen.

### 3.4 Library Screen

The Library indexes up to 4,096 supported books on the SD card and shows their titles and authors without requiring you to remember their folders. Its three tabs provide different views. An arrow beside the active tab shows the sort direction:

- **Recent** shows the books you opened most recently (up to ten) at the top, followed by the rest of the library ordered by when each file arrived on the card. Down shows the newest first; up shows the oldest files first, without the opened books on top. With **Hide New Files in Recent** turned on, the tab lists only the books you opened: down shows the most recently opened first, and up shows the least recently opened first. The setting applies only while no search is active; search results include books you have not opened.
- **Title** groups books by the first letter of the title. Up sorts A-Z and down sorts Z-A. Titles beginning with numbers or punctuation appear under `#`; letters from non-English scripts, including Hebrew, have their own groups.
- **Author** groups books by author. Up sorts A-Z and down sorts Z-A.

`My Clippings.txt` and `crash_report.txt` are not listed in the Library. They remain available in the file browser.

On a button-only device:

- Use **Up/Down** or **Left/Right** to move one row at a time. Hold a direction to move a page at a time.
- Press **Confirm** to open the selected book.
- Press **Back** from the book list to focus the tabs. While the tabs are focused, press **Confirm** to switch to the next tab, hold **Confirm** to reverse the sort direction, press **Up** to open Search, or press **Down** to return to the list.
- In the Recent view, hold **Confirm** on a book to open its options: **Open**, **Remove from Recents** (opened books only), **Delete**, and **Refresh Library**.
- In the Title or Author views, hold **Confirm** on a book to collapse the list to its letter or author groups. The matching group remains selected. Press **Confirm** to enter a group, or **Back** to restore the exact book and position you came from.
- While a search is active in the Title or Author views, hold **Confirm** on a book to delete it. Press **Back** to clear the search.

On a touch device, tap tabs, books, and the Search icon directly. Tap the active tab again to reverse its sort direction. Swipe up or down to scroll. Long-press a book in the Recent view to open its options. Long-press a book in a Title or Author view to collapse to the group list, then tap a group to expand it. Swipe a row sideways to reveal a delete button. Tap the refresh icon in the header to rebuild the index.

The index is created automatically the first time the Library is opened, and it is rebuilt after books are added through file transfer. To pick up other file changes or updated metadata, choose **Refresh Library** from a Recent book's options, or tap the refresh icon on a touch device. **Settings → Library → Refresh Library** does the same from any device, including when the Library shows no books. The **Use Book Metadata** setting controls whether the index reads titles and authors stored inside books.

### 3.5 File Transfer Screen

The File Transfer screen allows you to upload and manage files on the device. When you enter the screen, choose **Join a Network**, **Calibre Wireless**, or **Create Hotspot**. The reader then starts the web server for the selected mode. The screen also lists **OPDS Browser**, which opens your OPDS catalogs; with no server configured it opens the server list so you can add one (see [OPDS Servers](#365-opds-servers-multiple-libraries)). When the plugin system is off and a server is configured, OPDS Browser is on the Home screen instead.

See the [web server docs](./docs/webserver.md) for more information on how to connect to the web server and upload files.

The web interface also supports **WebDAV**, allowing you to mount the device as a network drive and manage files directly from your computer's file manager.

Download links for files already on the device are available in the web interface, so you can retrieve books or screenshots over Wi-Fi without connecting a cable.

A **Wi-Fi signal strength indicator** (dBm) is displayed on-screen during joined-network web server sessions.

> [!TIP]
> Advanced users can also manage files programmatically or via the command line using `curl`. See the [web server docs](./docs/webserver.md) for details.
> [!TIP]
> If your EPUBs have compatibility issues, you can run the built-in **EPUB Optimizer** directly from the device to clean up and reprocess books for better rendering.

### 3.5.1 Calibre Wireless Transfers

CrossPoint supports sending books from Calibre using the CrossPoint Reader device plugin.

#### Installing the Plugin in Calibre

If you don't already have the plugin installed:

1. Head to https://github.com/crosspoint-reader/calibre-plugins/releases to download the latest version of the crosspoint_reader plugin.
2. Download the zip file.
3. Open Calibre → Preferences → Plugins → Load plugin from file → Select the zip file.
4. Restart Calibre.

#### Configuring the CrossPoint Plugin in Calibre
1. In Calibre select Preferences.
2. In the Preferences dialog select Plugins.
3. In Plugins search for "crosspoint".
4. Click on "Customize plugin".
5. Update the value for "Host" to match the IP for your device.
6. Leave the other settings as they are.
7. [optional] Modify the "Upload path" to point to a subfolder other than the root "/" folder. Enter this as a path relative to the root folder. Example: `/mybooks`
8. Restart Calibre.

<img width="420" height="385" alt="Image" src="https://github.com/user-attachments/assets/01fc7e33-a9a7-48ba-9e26-2e68d1f9daec" />

#### Uploading Books

To upload a book using the CrossPoint plugin in Calibre:

1. On the device: File Transfer -> Calibre Wireless, then join a network.
2. Select one or more books.
3. Right-click on that selection.
4. Select "Send to Device" > "Send to main memory"

The CrossPoint plugin will connect to your device, create a folder for the book's author in the root folder (or the folder you configured for the plugin), then copy the book into that folder.

<img width="783" height="310" alt="Image" src="https://github.com/user-attachments/assets/741b0909-2e1d-4f16-8af0-2c43fbda5ce6" />

#### Removing a Book

Books cannot be removed from your device through Calibre. Use the web interface instead.

### 3.6 Settings

Settings are grouped into **System**, **Display**, **Reader**, **Controls**, **Library**, and **Connectivity**. System contains language, keyboard layouts, hidden-file visibility, file-extension visibility, Clock (where available), firmware updates, and About. Library contains Use Book Metadata, Hide New Files in Recent, Clear Read Books from Recent List, Move Finished Books to Read Folder, and Refresh Library. Time to Sleep is under Display; Clear Reading Cache is under Reader. Connectivity contains Wi-Fi, Bluetooth Page Turner, Audio Output (EchoPoint only), CrossPoint Sync, OPDS, and the Plugins toggle. The options below describe these settings.

#### 3.6.1 Display

- **Sleep Screen**: Which sleep screen to display when the device sleeps:
  
  - "Dark" (default) - The default dark Crosspoint logo sleep screen
  - "Light" - The same default sleep screen, on a white background
  - "Custom" - Custom images from the SD card; see [Sleep Screen](#37-sleep-screen) below for more information
  - "Cover" - The book cover image
  - "None" - A blank screen
  - "Cover + Custom" - The book cover image while actively reading, falls back to "Custom" behavior otherwise
  - "Quick resume" - The text of the last page read will be displayed on the sleep screen and a moon icon is shown on the edge of the screen. Waking up the device will return to the same page of the opened book. This is useful for quickly resuming reading without waiting for the device to fully wake up and load the book.
  - "Transparent" - A transparent overlay image drawn over the current screen; see [Sleep Screen](#37-sleep-screen) below for more information
  - "Cover + Transparent" - The transparent overlay image drawn over the cover of the last opened book, falls back to "Transparent" behavior if there is no book cover
- **Sleep Screen Cover Mode**: How to display the book cover or custom sleep image:
  
  - "Fit" (default) - Scale the image to fit centered on the screen, padding with white borders as necessary
  - "Crop" - Scale the image and crop as necessary to try to fill the screen

- **Sleep Screen Cover Filter**: What filter will be applied to the book cover when "Cover" sleep screen is selected:
  
  - "None" (default) - The cover image will be converted to a grayscale image and displayed as it is
  - "Contrast" - The image will be displayed as a black & white image without grayscale conversion
  - "Inverted" - The image will be inverted as in white & black and will be displayed without grayscale conversion

- **Quick Resume on Timeout**: Whether to enable the "Quick Resume" sleep screen when the device goes to sleep due to inactivity (Display > Time to Sleep). This is useful for quickly resuming reading without waiting for the device to fully wake up and load the book. This overwrites the Sleep Screen Cover Mode when enabled.

- **Status Bar**: Configure the status bar displayed while reading:
  
  - "None" - No status bar
  - "No Progress" - Show status bar without reading progress
  - "Full w/ Percentage" - Show status bar with book progress (as percentage)
  - "Full w/ Book Bar" - Show status bar with book progress (as bar)
  - "Book Bar Only" - Show book progress (as bar)
  - "Full w/ Chapter Bar" - Show status bar with chapter progress (as bar)

- **Hide Battery %**: Configure where to suppress the battery percentage display in the status bar; the battery icon will still be shown:
  
  - "Never" (default) - Always show battery percentage
  - "In Reader" - Show battery percentage everywhere except in reading mode
  - "Always" - Always hide battery percentage

- **Refresh Frequency**: Set how often the screen does a full refresh while reading to reduce ghosting; options are every 1, 5, 10, 15, or 30 pages.

- **UI Theme**: Set which UI theme to use:
  
  - "Classic" - The original Crosspoint theme
  - "Lyra" - The new theme for Crosspoint featuring rounded elements and menu icons
  - "Lyra Extended" - Lyra, but displays 3 books instead of 1 on the **[Home Screen](#31-home-screen)**
  - "RoundedRaff" - A rounded theme with additional visual styling

- **UI Font**: Choose the font used for menus, library titles, and other interface text. See [Menu Fonts](docs/sd-card-fonts.md#menu-fonts) for supported files and sizes.

- **Sunlight Fading Fix**: Configure whether to enable a software-fix for the issue where white X4 models may fade when used in direct sunlight:
  
  - "OFF" (default) - Disable the fix
  - "ON" - Enable the fix

#### 3.6.2 Reader

- **Reader Font Family**: Choose the font used for reading:
  
  - "Noto Sans" (default) - Google's sans-serif font
  - Installed SD card families

- **Reader Font Size**: Choose a point size. The built-in font offers 12, 14, 16, and 18 pt. Direct TTF/OTF/TTC fonts offer every whole point size from 8 pt up to a device-dependent maximum. A `.cpfont` family offers the sizes installed for that family.

- **Reader Line Spacing**: Space added between lines, as a percentage of font size: 0%, +10%, +20% (default), +30%, +45%, +60%, or +75%.

- **Reader Screen Margin**: Controls the screen margins in Reading Mode between 5 and 40 pixels in 5-pixel increments.

- **Reader Paragraph Alignment**: Set the alignment of paragraphs; options are "Justified" (default), "Left", "Center", or "Right".

- **Embedded Style**: Whether to use the EPUB file's embedded HTML and CSS stylisation and formatting; options are "ON" or "OFF".

- **Publisher Fonts**: On devices with external RAM, open **Text Settings → Style** to choose how fonts embedded in an EPUB are used. **Embedded Style** must be on, and the book must contain supported font files.
  - **Off**: Use your selected reading font instead of the book's embedded fonts.
  - **Ignore Body Font** (default): Use your selected reading font instead of the publisher's main body font. Allow other embedded fonts from the book. Text using the same font family as the book's body also uses your selected reading font.
  - **All Text**: Use the book's embedded fonts wherever they are specified and supported, with your reading font as the fallback.

- **Hyphenation**: Whether to hyphenate text in Reading Mode; options are "ON" or "OFF". Korean text wraps only at spaces when "OFF"; when "ON", a Korean word may also wrap at the end of a line between syllables or where it meets digits, Latin letters, or brackets (no hyphen is drawn).

- **Reading Orientation**: Set the screen orientation for reading EPUB files:
  
  - "Portrait" (default) - Standard portrait orientation
  - "Landscape CW" - Landscape, rotated clockwise
  - "Inverted" - Portrait, upside down
  - "Landscape CCW" - Landscape, rotated counter-clockwise

- **Extra Paragraph Spacing**: Set how to handle paragraph breaks:
  
  - "ON" - Vertical space will be added between paragraphs in Reading Mode
  - "OFF" - Paragraphs will not have vertical space added, but will have first-line indentation

- **Dictionary**: Select the StarDict dictionary used for word lookups while reading, or "None" to disable lookups. *(Only shown when at least one dictionary folder exists under `/dictionaries/` on the SD card — see [docs/dictionary.md](docs/dictionary.md) for setup and usage.)*

- **Text Anti-Aliasing**: Whether to show smooth grey edges (anti-aliasing) on text in reading mode. Note this slows down page turns slightly.

- **Images**: How embedded images (JPG/PNG/GIF) in EPUB files are shown. GIFs render only the first frame; interlaced GIFs are not supported.
  - **Display** (default): images in gray levels. Pages with images take an extra grayscale refresh.
  - **Placeholder**: the image's alt text in place of the image.
  - **Suppress**: images are left out.
  - **Black & White**: images drawn as a black-and-white dot pattern. Pages with images turn like text pages, without the extra refresh.

- **Focus Reading**: Bolds the first part of each word to create visual fixation points, similar to Bionic Reading. This can help improve reading speed and focus; options are "ON" or "OFF" (default).

#### 3.6.3 Controls

Controls are grouped into Home button gestures, Power button, Front buttons,
Side buttons, and Taps and gestures where supported by the device. See the
[Controls guide](docs/controls.md) for the menu hierarchy and X4 Pro double-click actions.

- **Remap Front Buttons**: A menu for customising the function of each bottom edge button.

- **Layout (reader only)**: Swap the order of the up and down side buttons from "Prev/Next" (default) to "Next/Prev". You can also disable them entirely. This change is only in effect when reading.

- **Orient Front Buttons**: Make front-button directions follow the reading orientation. Available on devices without touch.
- **Orient Side Buttons**: Available on all supported devices with side page buttons, including touch and button-only devices. Reverse the reader's selected **Layout (reader only)** in both landscape modes when enabled. Normal portrait always keeps the selected layout, and upside-down portrait always reverses it, whether this option is on or off. Layouts that give both buttons the same action, or disable them, are unchanged. This option is off by default, including when upgrading from a version without it. Existing saved choices are preserved.

- **Page turn long press**: Set the action for a long press of a page-turn button.
  Open **Settings → Controls → Front buttons** or **Settings → Controls → Side buttons** on supported devices.
  Both entries change the same setting:

  - "Off" (default) - No special long-press action.
  - "Chapter Skip" - In EPUBs, hold Next to open the next chapter or Previous to return to the chapter start. At the chapter start, hold Previous to open the previous chapter.
  - "Orientation Change" - Hold a page-turn button to rotate the reading orientation.

- **Menu long press**: Selects the function bound to holding the menu button (Confirm) while reading an EPUB. **Cycles through the available functions** each time the setting is selected — additional functions may be added in future releases, so this is not a binary on/off toggle. A short press of Confirm always opens the reader menu as normal:
  - "Bookmark" (default) - Hold Confirm (~0.4 second) to drop a bookmark at the current page.
  - "CrossPoint Sync" - Hold Confirm (~1 second) to launch KOReader sync directly.
  - "Dictionary" - Hold Confirm (~0.4 second) to start dictionary word selection on the current page (see [docs/dictionary.md](docs/dictionary.md)).
  - "Create Clipping" - Hold Confirm (~0.4 second) to start clipping selection on the current page.
  - "Disabled" - Long-press is ignored; only short-press opens the reader menu.

- **Short click**: Controls the effect of a short click of the power button:
  
  - "Ignore" (default) - Require a long press to turn off the device
  - "Sleep" - A short press puts the device into sleep mode
  - "Page Turn" - A short press in reading mode turns to the next page; a long press turns the device off
  - "Links and Footnotes" - A short press in reading mode opens link selection. If the page has only one link, it opens directly. After following a link, a short press returns to the previous location.
  - "Refresh" - A short press triggers a manual full-screen refresh, useful for clearing ghosting

#### 3.6.4 System

**About** shows hardware and firmware information. On EEGO Reader A4, it also shows the factory UID, matching the stock firmware. If the UID cannot be read, its value shows **Error.**

- **Time to Sleep** (**Settings → Display**): Set the duration of inactivity before the device automatically goes to sleep; options are 1, 3, 5, 10 (default), 15 or 30 minutes.

- **Wi-Fi Networks**: Connect to Wi-Fi networks for file transfers and firmware updates.

- **Bluetooth Page Turner** (**Settings → Connectivity**): Enable Bluetooth, then open **Scan for Remotes** to connect a page turner. **Paired Remotes** lists saved remotes; selecting a row marked **Forget** removes it. Once connected, open **Map Buttons**, choose a page, chapter, Confirm, Back, reader menu, or clipping action, and press the remote button within 15 seconds. Release the button within 15 seconds: a hold of at least 0.7 seconds is mapped separately from its tap. If the remote never reports a release, learning waits 15 seconds and saves the press as a tap. Hold Confirm on an action, or long-press its row, to clear it. Back cancels learning or returns to the Bluetooth menu. Mapping is optional: without custom mappings, the default remote controls remain available. Each button gesture maps to one action; assigning it again replaces its previous action. Confirm and Back act like the device buttons while reading and in the reader list menu. Next/Previous Page navigate items while a reader menu is open and turn pages when it is closed. Bluetooth can also be toggled from the reader list menu or the toolbar’s **More** menu.

- **Audio Output** (**Settings → Connectivity**, EchoPoint only): See [Audiobooks](#39-audiobooks-echopoint).

- **CrossPoint Sync**: Settings for syncing book progress with CrossPoint Sync or a compatible KOSync server. **Smart sync** is the default for new configurations and auto-resolves simple push/pull decisions. Existing credential files retain **Ask every time** when migrated; you can switch Sync Behavior at any time if you prefer manual confirmation.

- **OPDS Servers**: Manage one or more OPDS [(Open Publication Distribution System)](https://en.wikipedia.org/wiki/Open_Publication_Distribution_System) libraries for browsing and downloading books. See [OPDS Servers (Multiple Libraries)](#365-opds-servers-multiple-libraries) below.

- **Clear Reading Cache** (**Settings → Reader**): Clear the internal SD card cache.

- **Use book metadata**: Read the title and author stored inside each book when the Library index is rebuilt. When disabled or unavailable, the Library uses the filename.

- **Refresh Library** (**Settings → Library**): Rescan the SD card for books while preserving the arrival history of books already in the index.

- **Check for updates**: Check for firmware updates over Wi-Fi. EchoPoint installs only full EchoPoint releases this way (see [Audiobooks](#39-audiobooks-echopoint)). Firmware can also be updated without a USB connection by copying a firmware `.bin` file to the SD card and using **SD Card Firmware Update**. Neither option is available on the BOOX Picco, which is updated over USB.

- **Plugins** (**Settings → Connectivity**): Enable or disable SD-card plugins. Clean installs start disabled; upgrades with existing plugins are kept enabled automatically. Disabling plugins leaves all plugin files on the SD card but stops plugin discovery and execution until they are enabled again.
  - Enabling plugins immediately adds **Plugins** to the Home screen, even when no plugins are installed yet. Sideloaded SD-card plugins work without Plugin Hub.
  - Open **Home → Plugins** to view installed plugins. Hold **Confirm** on a selected installed plugin for one second (or long-press its row on a touch device) to open an uninstall confirmation. Confirming deletes that plugin's installed folder and files; cancelling leaves it installed. If no usable on-device Plugin Hub is available and its installer has not been hidden, a **Plugin Hub — Download, discover, and update plugins** entry is also shown. A manually sideloaded Hub with a valid `device.json` is recognized without requiring the optional README or browser files.
  - Selecting that Plugin Hub entry offers **Install**, **Hide**, or **Cancel**. **Install** downloads Plugin Hub over Wi-Fi. If you back out of Wi-Fi selection, installation is cancelled, Wi-Fi is turned back off, and you return to Plugins with the installer still available. **Hide** removes only the Plugin Hub install entry; it does not disable plugins or affect sideloaded plugins. **Cancel** leaves the entry unchanged.
  - **Hide** persists across reboots. Setting **Settings → Connectivity → Plugins** to **Enabled** again brings the installer back.
  - Plugins with web settings appear on the **Plugins** page of the web UI while **File Transfer** is running. Its link is hidden while plugins are disabled.
  - Plugin Hub is optional. Users who prefer manual installation can download it directly from [crosspoint-plugin-hub releases](https://github.com/crosspoint-reader/crosspoint-plugin-hub/releases) and copy/extract the `pluginhub` folder so it ends up at `/.crosspoint/plugins/pluginhub/`, `/plugins/pluginhub/`, or `/.plugins/pluginhub/`. Once installed, Plugin Hub appears as a normal entry under **Home → Plugins**.

- **Language**: Set the UI language. CrossPoint supports 32 languages: English, Spanish, French, German, Czech, Brazilian Portuguese, European Portuguese, Russian, Swedish, Romanian, Catalan, Ukrainian, Belarusian, Italian, Polish, Finnish, Danish, Dutch, Turkish, Kazakh, Hungarian, Lithuanian, Slovenian, Valencian, Hebrew, Arabic, Slovak, Bosnian, Vietnamese, Norwegian Bokmål, Indonesian, and Orangutan.

- **Manage Fonts**: Browse, download, and manage custom font families installed from the SD card. See [Custom Fonts (SD Card)](#38-custom-fonts-sd-card) for more information.

#### 3.6.5 OPDS Servers (Multiple Libraries)

CrossPoint supports saving multiple OPDS servers and switching between them when browsing catalogs. Browse them from **OPDS Browser** on the Home screen (plugin system off and a server saved), otherwise from **File Transfer -> OPDS Browser**.

1. Open **Settings -> Connectivity -> OPDS Servers**.

2. Select **Add Server** to create a new entry, or select an existing server to edit it.

3. Configure these fields:
   
   - **Server Name**: Optional display name (for example, "Home Calibre" or "Public Catalog").
   
   - **OPDS Server URL**: Full catalog root URL (for Calibre Content Server, usually ends with `/opds`).
   
   - **Username / Password**: Optional credentials for authenticated servers.

4. Use **Delete Server** inside a server entry to remove it.

Behavior notes:

- You can store up to 8 OPDS servers.
- OPDS authentication supports HTTP Basic auth. If you use Calibre Content Server with authentication enabled, set it to Basic (not Digest).

You can also manage OPDS servers from the web interface while in File Transfer mode:

1. Connect to the device web UI.
2. Open `http://<device-ip>/settings`.
3. Use the **OPDS Servers** card to add, edit, or delete entries.

For web-based Wi-Fi network management, see [Web Settings (Wi-Fi + OPDS)](#366-web-settings-wi-fi--opds).

#### 3.6.6 Web Settings (Wi-Fi + OPDS)

While in **File Transfer** mode, the web settings page includes management cards for both **Wi-Fi Networks** and **OPDS Servers**.

1. On device: open **File Transfer** and connect through **Join a Network** or **Create Hotspot**.
2. In a browser, open `http://<device-ip>/settings` or `http://crosspoint.local`.
3. In **Wi-Fi Networks**, add, edit, or delete saved network entries (SSID + optional password).
4. In **OPDS Servers**, add, edit, or delete OPDS catalogs.

Behavior notes:

- Passwords are never shown back in the web UI after saving.
- Leaving Password blank while editing keeps the existing saved password unchanged.
- The web UI can save hidden-network SSIDs, but connecting to hidden networks still depends on the device-side Wi-Fi connection flow.

#### 3.6.7 KOReader Sync Quick Setup

CrossPoint can sync reading progress with KOReader-compatible sync servers.
It also interoperates with KOReader apps/devices when they use the same server and credentials.

**Server Type** controls which progress and metadata format CrossPoint sends:

- **CrossPoint** - For the default service or a self-hosted CrossPoint-compatible sync server. Sends standard KOReader progress plus CrossPoint's richer reading position when available.
- **KoSync** - For standard KOReader Sync servers such as `sync.koreader.rocks` or `koreader/kosync`. Uses the strict standard payload without CrossPoint-specific rich position data.
- **Other** - For custom servers that explicitly support CrossPoint's enhanced payload. Rich position is enabled, and when **Send Metadata** is on CrossPoint may also send recognized ISBN, ASIN, series name, and series index in addition to title/author metadata.

**Send Metadata** remains the privacy switch for bibliographic data. Turn it off if you want to sync progress without sending title, author, ISBN/ASIN, or series information.

##### Option A: CrossPoint Sync Server (`sync.crosspointreader.com`, default)

When **Sync Server URL** is left empty, CrossPoint uses the free CrossPoint sync server at `https://sync.crosspointreader.com`. It speaks the standard KOReader sync protocol (so KOReader apps can use it too). CrossPoint records page starts as chapter-content offsets and sends the corresponding standard KOReader XPath, so devices with different fonts or layouts can return to the same text.

1. On each CrossPoint device:

   - Go to **Settings -> Connectivity -> CrossPoint Sync**.

   - Set **Username** and **Password** (enter the plain password; CrossPoint computes MD5 internally, and use the same values on all devices).

   - Leave **Sync Server URL** empty (or set it to `https://sync.crosspointreader.com`).

   - Set **Server Type** to **CrossPoint**.

   - On the first device, run **Sign Up** once to create the account directly from the device. On every other device, just run **Authenticate**.

Accounts are per server. Existing `sync.koreader.rocks` credentials do not exist on the CrossPoint server; either sign up again with the same username/password or use Option B to keep using the legacy server.

##### Option B: Legacy Public KOReader Server (`sync.koreader.rocks`)

Use this if you already sync KOReader devices against the official public server.

1. On each CrossPoint device:

   - Go to **Settings -> Connectivity -> CrossPoint Sync**.

   - Set **Sync Server URL** to `https://sync.koreader.rocks` (required; an empty URL now points at the CrossPoint server instead).

   - Set **Server Type** to **KoSync**.

   - Set **Username** and **Password** to your existing KOReader Sync credentials.

   - Run **Authenticate**.

2. If you do not have an account yet, run **Sign Up** on the device, or register once with curl:

```bash
USERNAME="user"
PASSWORD="pass"
PASSWORD_MD5="$(printf '%s' "$PASSWORD" | openssl md5 | awk '{print $2}')"

curl -i "https://sync.koreader.rocks/users/create" \
  -H "Accept: application/vnd.koreader.v1+json" \
  -H "Content-Type: application/json" \
  --data "{\"username\":\"$USERNAME\",\"password\":\"$PASSWORD_MD5\"}"
```

When this returns `HTTP 402` with `{"code":2002,"message":"Username is already registered."}`, pick a different username or use that existing account.

##### Option C: Self-Hosted Server (Docker Compose)

1. Start a sync server:

```bash
mkdir -p kosync-quickstart
cd kosync-quickstart

cat > compose.yaml <<'YAML'
services:
  kosync:
    image: koreader/kosync:latest
    ports:
      - "7200:7200"
      - "17200:17200"
    volumes:
      - ./data/redis:/var/lib/redis
    environment:
      - ENABLE_USER_REGISTRATION=true
    restart: unless-stopped
YAML

# Docker
docker compose up -d

# Podman (alternative)
podman compose up -d
```

> [!NOTE]
> `ENABLE_USER_REGISTRATION=true` is convenient for first setup. After creating your users, set it to `false` (or remove it) to avoid unexpected registrations.

2. Verify the server:

```bash
curl -H "Accept: application/vnd.koreader.v1+json" "http://<server-ip>:17200/healthcheck"
# Expected: {"state":"OK"}
```

3. Register a user once.
   CrossPoint authenticates against KOReader Sync (`koreader/kosync`) using an MD5 key, so register using the MD5 of your password:

> [!WARNING]
> Sending a reusable MD5-derived password over plain HTTP is insecure.
> Create unique sync-only credentials and do not reuse main account passwords.
> Prefer `https://<server-ip>:7200` whenever traffic leaves a fully trusted LAN or when using untrusted networks.
> Use `curl -k` only for self-signed certificate testing.

```bash
USERNAME="user"
PASSWORD="pass"
PASSWORD_MD5="$(printf '%s' "$PASSWORD" | openssl md5 | awk '{print $2}')"

curl -i "http://<server-ip>:17200/users/create" \
  -H "Accept: application/vnd.koreader.v1+json" \
  -H "Content-Type: application/json" \
  --data "{\"username\":\"$USERNAME\",\"password\":\"$PASSWORD_MD5\"}"
```

If this returns `HTTP 402` with `{"code":2002,"message":"Username is already registered."}`, the account already exists.

4. On each CrossPoint device:
   
   - Go to **Settings -> Connectivity -> CrossPoint Sync**.
   
   - Set **Username** and **Password** (enter the plain password; CrossPoint computes MD5 internally, and use the same values on all devices).
   
   - Set **Sync Server URL** to `http://<server-ip>:17200`.

   - Set **Server Type** to **KoSync**.
   
   - Run **Authenticate**.

If you use the HTTPS listener, use `https://<server-ip>:7200` (`curl -k` only for self-signed certificate testing).

##### Syncing While Reading

Once any of the options above is set up, press **Confirm** while reading to open the reader menu, then select **Sync Progress**. Alternatively, set **Settings -> Controls -> Front buttons -> Menu long press** to **CrossPoint Sync** and hold Confirm to launch sync directly.

- **Sync Clippings** is off by default. Enable it only for a compatible CrossPoint Sync server; manual **Sync Progress** then uploads and downloads this book’s clippings too. Leave it off for ordinary KOSync servers.
- With the server type set to **CrossPoint** or **Other**, manual **Sync Progress** also syncs this book's bookmarks and uploads your reading sessions, if the server offers these features. If it does not, or this step fails, progress sync still continues.
  - **Bookmarks:** each bookmark's position, text excerpt, and name are uploaded. Bookmarks added, renamed, or deleted on one device appear on your other devices after they sync.
  - **Reading sessions:** CrossPoint records each reading session in `/.crosspoint/reading_sessions.jsonl` on the SD card, even before sync is set up, and never trims that file. Each line also stores the book's path and title, which are not uploaded. A sync uploads sessions the server does not have yet, up to 200 per sync, so a long history is uploaded over several syncs. Each session carries the book id, start time, active reading time, time zone offset, and an id that includes this device's hardware address.
- **Sync On Sleep** is off by default. When it is on and you put the device to sleep from an EPUB, CrossPoint joins a saved Wi-Fi network that is in range, preferring the last one you used (if the battery is at least 20%), and syncs that book after the sleep screen appears: bookmarks, reading sessions, clippings if enabled, and your position. Your position is uploaded only when the server is not further ahead; a further position on the server waits for a manual **Sync Progress**. Going to sleep takes a few seconds longer and uses more battery. If the network is not reachable, the device just sleeps.
- With **Sync Behavior** set to **Ask every time**, choose **Apply Remote** to jump to remote progress or **Upload Local** to push current progress.
- With **Sync Behavior** set to **Smart sync**, CrossPoint auto-resolves simple cases: upload when no remote progress exists, confirm and leave both unchanged when local and remote progress are already synchronized, upload when local progress is further ahead, or apply remote when remote progress is further ahead.

### 3.7 Sleep Screen

The **Sleep Screen** setting controls what is displayed when the device goes to sleep:

| Mode               | Behavior                                                                                                                     |
| ------------------ | ---------------------------------------------------------------------------------------------------------------------------- |
| **Dark** (default) | The CrossPoint logo on a dark background.                                                                                    |
| **Light**          | The CrossPoint logo on a white background.                                                                                   |
| **Custom**         | A custom image from the SD card (see below). Falls back to **Dark** if no custom image is found.                             |
| **Cover**          | The cover of the currently open book. Falls back to **Dark** if no book is open.                                             |
| **Cover + Custom** | The cover of the currently open book, shown only while actively reading. Falls back to **Custom** behavior when not reading. |
| **Transparent**    | A BMP or PNG overlay drawn over the current screen. Supports PNG and 32-bit BGRA alpha transparency, and treats white as transparent in regular BMPs. Falls back to **Dark** if no valid overlay image is found. |
| **Cover + Transparent** | The **Transparent** overlay drawn over the cover of the last opened book, from any screen. Falls back to **Transparent** behavior if there is no book cover, and to the plain cover if no valid overlay image is found. |
| **None**           | A blank screen.                                                                                                              |

#### Cover settings

When using **Custom**, **Cover**, **Cover + Custom** or **Cover + Transparent**, two additional settings apply:

- **Sleep Screen Cover Mode**: **Fit** (scale to fit, white borders) or **Crop** (scale and crop to fill the screen).
- **Sleep Screen Cover Filter**: **None** (grayscale), **Contrast** (black & white), or **Inverted** (inverted black & white).

#### Custom images

To use custom sleep images, set the sleep screen mode to **Custom** or **Cover + Custom**, then place images on the SD card:

- **Multiple Images (recommended):** Create a `.sleep` directory in the root of the SD card and place any number of `.bmp` images inside. One will be randomly selected each time the device sleeps. (A directory named `sleep` is also accepted as a fallback.)
- **Single Image:** Place a file named `sleep.bmp` in the root directory. This takes priority over the `.sleep`/`sleep` directories.

Like book covers, custom images are scaled to the screen using **Sleep Screen Cover Mode**. The first sleep with a new image takes longer while it is converted.

#### Transparent overlay images

To use transparent sleep overlays, set the sleep screen mode to **Transparent** or **Cover + Transparent**, then place BMP or PNG files on the SD card:

- **Multiple Images (recommended):** Create a `.sleep-overlay` directory in the root of the SD card and place any number of valid overlay `.bmp` or `.png` images inside. One will be randomly selected each time the device sleeps. A directory named `sleep-overlay` is also accepted as a fallback.
- **Single Image:** Place `sleep-overlay.bmp` or `sleep-overlay.png` in the root directory. A root BMP takes priority over a root PNG, and both take priority over the `.sleep-overlay`/`sleep-overlay` directories.

Transparent overlay files are intentionally separate from normal sleep images. Regular BMP formats supported by CrossPoint are accepted; white pixels leave the existing screen unchanged. For per-pixel alpha transparency, use a PNG with an alpha channel or a 32-bit BGRA BMP with both visible and non-opaque pixels. Opaque white pixels in alpha images erase the content behind them.

> [!TIP]
> For best results:
> - For non-transparent **Custom** mode, use uncompressed BMP files with 24-bit color depth.
> - For **Transparent** mode, use a PNG or uncompressed 32-bit BGRA BMP for per-pixel alpha, or a regular BMP for white-as-transparent artwork.
> - X4: Use a resolution of 480x800 pixels to match the device's screen resolution.
> - X3: Use a resolution of 528x792 pixels to match the device's screen resolution.

> [!TIP]
> You can set an image as the sleep screen cover directly from the BMP image viewer in the **[Browse Files](#33-browse-files-screen)** screen. On touch devices, long-press the image.

---

### 3.8 Custom Fonts (SD Card)

Noto Serif and OpenDyslexic are optional SD card fonts. Install `NotoSerif` to use
the former built-in serif family. On upgrade, an existing Noto Serif selection
uses `NotoSerif` if installed; otherwise, the reader switches to Noto Sans. After
installing the family later, select it in **Settings → Reader → Font Family**.

CrossPoint loads additional fonts from the SD card. Custom fonts can add Chinese, Japanese, Korean, and other scripts that the built-in reader fonts lack. If your device have external RAM, you can copy `.ttf`, `.otf`, and `.ttc` files directly. Otherwise, use `.cpfont` files made from those fonts. 

There are three ways to install fonts:

1. **Download from device (recommended):** Go to **Settings -> Reader -> Manage Fonts**, browse the available font families, and select one to download over Wi-Fi.
2. **Upload via web interface:** While in **File Transfer** mode, open the web UI and use the **Fonts** tab to upload `.cpfont` files. If your device has external RAM, the Fonts tab also accepts `.ttf` and `.otf` files. Choose the folder that contains the font family's files; the picker selects folders, not single files. The Fonts tab does not accept `.ttc` files; on devices with external RAM, copy those to the SD card instead (see item 3).
3. **Manual SD card copy:** Copy `.cpfont` families from the [crosspoint-fonts repository](https://github.com/crosspoint-reader/crosspoint-fonts) to `/.fonts/` or `/fonts/`. If your device have external RAM, you can also copy TTF/OTF/TTC files there without conversion.

Once installed, custom fonts appear in **Settings → Reader → Font Family** alongside the built-in fonts.

If the reader shows **Damaged font file**, a `.cpfont` file on the SD card is broken (for example, from an interrupted copy). The affected characters are drawn blank. Delete the font family's folder and install it again.

See [docs/sd-card-fonts.md](./docs/sd-card-fonts.md) for full installation details and SD card folder structure.

---

### 3.9 Audiobooks (EchoPoint)

The audiobook player is part of EchoPoint for the Metalio E-Ink 4: the release firmware (`echopoint-<version>-metalio_eink4.bin`) and local `metalio_eink4-audiobook` builds. It is also part of EchoPoint for the Metalio E-Ink 4 Plus (`echopoint-<version>-metalio_eink4_plus.bin`). CrossPoint firmware does not have it.

- **Opening a book**: `.mp3`, `.m4b` and `.m4a` files appear in **Browse Files**. An MP3 inside a folder plays all of that folder's MP3 files, in name order, as one book. An MP3 at the card root, or an M4B/M4A file, is a book on its own. Selecting a book file opens the player and starts playing. A book you played before continues where it stopped; otherwise a folder book starts at the file you selected. Books you open appear in the Home screen's recent books and the Library's **Recent** tab.
- **Player**: The large round button plays or pauses (filled while playing, outlined while paused); beside it are 30-second skips and the previous and next chapter. The previous-chapter button restarts the current chapter once it has played for a few seconds. Drag the chapter slider, or tap a point on it, to move within the current chapter: while your finger is down it shows the time you will land on, and playback moves there when you lift it. Under the buttons (beside them in landscape) are the speed (**−** and **+** step through 0.75×, 1×, 1.25×, 1.5×, 1.75× and 2×, keeping the pitch), the chapter list, the output button and the volume slider. The output button shows the output and its state: the speaker, headphones or (on the Metalio E-Ink 4 Plus) the USB-C DAC, a dot when the headphones are connected, and a gray background while the output is being set up or searched. It opens Audio Output. **Confirm** plays or pauses, and **Up**/**Down** (the volume keys) change the volume. Times are shown in whole minutes, and to the second while you drag.
- **Background playback**: **Back** leaves the player and the book keeps playing. Open it again from the Home screen or the Library's **Recent** tab to return to the player. The device does not go to sleep on its own while a book plays; after three hours without a button press or touch, playback pauses so it can.
- **Saved position**: The position is saved when you pause, every 30 seconds while playing, and when the device sleeps. Playback stops when the device sleeps or restarts, when USB Drive or a firmware update starts, and when the book's files are renamed or deleted. A finished book starts again from the beginning. If the saved position cannot be reached, for example because the file was replaced by a shorter one, nothing plays and the player shows **Cannot play from …** with the time in the chapter. The position stays saved until you press Play or move to another place. Play starts that chapter from its beginning, or the last chapter that is still in the file.
- **Unexpected restarts**: If the device restarts or loses power while an audiobook, read aloud or a book's narration is playing, the next start shows a screen that says which one stopped and why, for example **Read Aloud stopped: the device restarted (watchdog). Free RAM then: 19 KB.** It shows once; **Back** goes to the Home screen. If the details were added to `crash_report.txt` at the root of the card, the screen says so; include that file in a bug report. A later system crash replaces `crash_report.txt`, so copy the file to a computer soon. Nothing is shown when playback was paused, or when sleep, USB Drive, a firmware update or a restart by the firmware closed the audio first. While sound plays, a Bluetooth page turner that runs short of memory turns off instead of restarting the device, so the sound keeps playing. The reading status bar may show **Bluetooth failed**. The page turner usually works again after the device has slept.
- **Control center**: Swipe down from the top edge. It shows one audio card, chosen when it opens. While an audiobook is open, playing or paused, its card shows, also over an EPUB book. Starting read aloud or a book's narration closes the audiobook, and the read-aloud card then shows in its place. With no audiobook open, an open EPUB book shows the [Read Aloud](#310-read-aloud-echopoint) card instead. The audiobook card opens the player: for the book that is open, or your most recent audiobook that is still on the card, which opens paused (with none, it opens the file browser). Its second line shows the chapter and playback state (with no book open, what the audio output is doing). While the audio output is being set up, the line shows that step and the seconds left instead, for example **Connecting …: 40 s left**, where … is the headphones' name. When the output stops or fails, it shows why, for example **Headphones disconnected**. After read aloud or a book's narration stopped the audiobook, it shows which one stopped it, unless the audio output is busy or has just failed. While a book is open there are also the chapter slider and the previous chapter, 30-second back and forward skips, play/pause (also **Confirm** on a board without a frontlight, such as the E-Ink 4) and next chapter buttons. The volume slider (also **Up**/**Down**) ends with an output button. It shows the output and its state: the speaker, headphones or (on the Metalio E-Ink 4 Plus) the USB-C DAC, a dot when the headphones are connected, and a gray background while the output is being set up or searched. It opens Audio Output, where you change the output. A book that is playing pauses when you change the output. Its line counts down while the new output is set up, then shows **Ready on …: press Play** with the output's name, or why the output did not come up. The book never continues by itself: press Play.
- **Power button**: In **Settings → Controls → Power button**, set **Short click** or **Double click** to **Play/Pause Audiobook**. It plays or pauses the open book from any screen, including while reading; with no book open it does nothing. Holding the button still puts the device to sleep.
- **Audio output** (**Settings → Connectivity → Audio Output**):
  - Only this screen changes where sound plays, the Bluetooth Headphones switch and the saved headphones. Opening it does not stop playback.
  - **Sound Plays On**: on the Metalio E-Ink 4 Plus, tap it to open a list of outputs, with the current one marked: **Speaker**, your saved headphones (only while **Bluetooth Headphones** is on and headphones are paired) and **USB-C DAC**. On the Metalio E-Ink 4 it switches between **Speaker** and your saved headphones.
    - On the E-Ink 4, it cannot choose headphones while **Bluetooth Headphones** is off or none are paired. The line under it then says **Turn on Bluetooth Headphones first** or **Pair headphones first**, unless it still shows an output message, such as **Ready on …: press Play**.
    - The same line shows the countdown while the output is set up, then **Ready on …: press Play**, with the output's name.
    - Changing it while something plays asks first, then pauses. Nothing plays again until you press Play.
  - **Bluetooth Headphones**: Off means the device never connects to or searches for headphones. Off does not power down the audio module, free memory or turn off its radio. Turning it off while headphones are the output asks first, then switches to the speaker (**Disconnecting headphones**); anything that was playing stays paused until you press Play.
  - The saved headphones' row shows **Connected**, **Connecting...** or **Not connected**, or **Not in use** while another output is in use (the speaker, or on the Metalio E-Ink 4 Plus the USB-C DAC). It opens **Connect Now** and **Forget Headphones**.
    - **Connect Now** tries once to connect the headphones and checks that sound comes through. It works only while they are the output.
    - **Forget Headphones** always asks. While headphones are the output, it switches to the speaker in the same step.
    - **Connect Now** and **Test Sound** work only while nothing plays; until then they read **Pause playback first**.
  - **Pair New Headphones** searches for up to 25 seconds. If something plays, it asks first; playback then pauses (**Paused for pairing**) until the search ends and you press Play.
    - Select your headphones. Once they connect they are saved. Only one set is saved: new headphones replace the old ones.
    - While the speaker is the output, the screen then asks **Use … for sound now?**, where … is the headphones' name. **Use headphones** makes them the output; **Keep speaker** (or Back) disconnects them. While USB-C DAC is the output, the button reads **Keep USB-C DAC**. They stay saved either way.
    - While headphones are the output, the new headphones become the output at once.
    - If the module never reports the end of a search, the **Search Again** row says so.
  - **Test Sound** sets up the chosen output (connecting the headphones if needed, or starting USB-C) and plays a short tone through it.
  - **Module Log** shows whether the last check found the module supplying the audio clock, and lists the last commands sent to it and its replies, for troubleshooting.
  - The last row points to the **Bluetooth Page Turner**, which has its own switch.
  - With Speaker chosen, the audio module is set to the speaker once at start-up, but only when **Bluetooth Headphones** is on or headphones are paired. Before sleep, if audio was used since start-up, the audio module is set back to the speaker. This can take a few seconds.
  - With headphones as the output, Play first connects them, with a countdown; if they do not connect, the reason is shown, for example **… not found**, where … is the headphones' name. If the headphones disconnect, playback pauses with **Headphones disconnected**. If they come back by themselves, the line reads **… back: press Play**. The device does not reconnect them, and nothing plays again until you press Play. Which headphones work depends on the board's audio module.
  - **USB-C DAC** (Metalio E-Ink 4 Plus only; the E-Ink 4 does not have it): a USB-C to 3.5 mm adapter with its own DAC chip is a third output. Audiobooks, read aloud and a book's narration all play through it.
    - Plug the DAC in, and unplug any charger, before you choose **USB-C DAC**: choosing it starts USB-C at once. The reader powers the USB-C port (5 V from the battery) only while a USB-C session runs. If no DAC is found, it shows **No USB-C DAC found** and powers the port off at once.
    - Nothing switches by itself. Plugging in a DAC does not choose it, and unplugging it never switches to the speaker. When it is unplugged, playback pauses and shows **USB-C DAC unplugged**; plug it back in and press Play.
    - While a USB-C session runs, the reader does not charge, and **USB Drive** and the USB serial console are unavailable, because the port is in host mode. Unplug any charger or computer first. With one connected, the reader does not start USB-C and shows **Unplug the charger first**. After you use USB Drive, turn the reader off and on before you use the DAC. The reader shows **Turn off and on to use USB-C** in that case, and also when it could not release the port cleanly or could not start USB-C (the charger or the boost did not respond). When it could not release the port, USB Drive does not start either until you turn the reader off and on. While USB-C starts, the status line shows **Starting USB-C**.
    - The port is powered off 30 seconds after sound stops (a paused book counts), and at once when you choose another output. Play powers it again, with a delay of about 1 second.
    - If the DAC stops taking audio, playback stops with **Sound stopped: USB-C DAC stalled**.
    - Supported: USB Audio Class 2 DACs that connect at high speed and take 16-bit stereo at 48 kHz. Only the Moondrop FreeDSP Mini has been tested. Other dongles, such as USB Audio Class 1 or full-speed-only ones, show **USB-C DAC not supported**. A passive USB-C to 3.5 mm adapter, without a DAC chip, cannot work: the Plus has no analog audio on its USB-C port.
    - The volume uses the reader's own volume control; the DAC's hardware volume is not used.
    - The USB-C session needs internal memory. When USB-C is the output, read aloud and a book's narration count that memory in their own check, so a start can be refused with their usual message (**Not enough memory for this voice**, or **Not enough memory to play the narration…**). If the DAC's own buffers cannot be allocated, the output shows **Not enough memory for USB-C**.
- **Sound quality**: Output is 16 kHz mono, which suits speech more than music. A USB-C DAC gets the same audio, sent as 48 kHz stereo.
- **Debug log**: **Settings → System → Debug Log to SD Card** writes the firmware's error and information lines to `/.crosspoint/debug.log` on the card about once a second. Above 2 MB the file becomes `debug.old.log` and a new one starts. Turn it off when you no longer need it. Release firmware leaves out debug lines; the Bluetooth module's commands and replies are on the **Module Log** screen.
- **Updates**: **Settings → System → Check for Updates** installs the newest full EchoPoint release from [hva-org/echopoint](https://github.com/hva-org/echopoint/releases). It does not offer pre-releases. To install a pre-release, copy its `.bin` file to the SD card and use **Settings → System → SD Card Firmware Update**. On the Metalio E-Ink 4 Plus it finds releases from 2.3.0-echo.1 on; this has not been tried on a Plus yet, and the SD card update is the tested way.

---

### 3.10 Read Aloud (EchoPoint)

Read aloud speaks EPUB books with text-to-speech that runs on the device ([vtts](https://github.com/tuanpmt/vtts)); nothing is sent to the internet. It is part of EchoPoint 2.0.0-echo.2 and later for the Metalio E-Ink 4, and for the Metalio E-Ink 4 Plus. The voices are AI-generated, not recordings of real people.

- **Voices**: Download `echopoint-voices-<version>.zip` from the [release page](https://github.com/hva-org/echopoint/releases) and copy its `voices` folder to the root of the SD card, so the card has `/voices/` with the voice files and `lex_en.bin`. Keep the file names. There are voices for English, Vietnamese, and Vietnamese with English words, each in two sizes: **S** starts faster and uses less memory, **M** sounds better.
- **Panels**: The Reader Menu has a row for each way to read a book aloud: **Read Aloud** (a voice) and **Book narration** (the book's own recording, see below). Each opens its panel: **Status**, **Start** (or **Pause** / **Resume**), **Stop**, **Audio Output** (a tap opens the Audio Output screen, the only place that changes the output), then that feature's settings. Each feature keeps its own speed and highlight. A row's value in the menu shows whether that feature is starting, playing or paused. Opening a panel does not start anything. **Start**, **Pause**, **Resume** and **Stop** close the panel; settings changed in it apply when it closes.
- **Voice files**: Each start with a voice checks that its file is on the card; the first time, it also copies the English word list into flash memory, which takes about 20 seconds. A missing file is reported then. Changing the voice or its size in the Read Aloud panel while nothing reads checks the new voice the same way.
- **Start, pause and resume**: **Start** in a panel closes it, loads the voice (a few seconds) or the narration, and starts reading at the page shown. If an audiobook is open (also when paused), or the other read-aloud feature is reading or paused, the panel asks first, as starting stops it. While either feature is starting, no panel offers **Start**. In the panel of a feature that is reading, the same row reads **Pause** or **Resume**. When the power button is set to **Play/Pause Audiobook**, it also pauses and resumes reading aloud. While a start waits, a message over the page says for what. For the audio output it shows the step and the seconds left, for example **Setting up the speaker: 44 s left**, **Connecting …: 40 s left** (with the headphones' name) or **Checking audio: 30 s left**; then **Loading voice** or **Loading the narration...**. After a resume, such a message shows only when that step takes more than a second. A start waits until the page shows the first sentence highlighted, then the sound begins. It does not wait when another screen covers the page (a start from the control center), when that feature's **Highlight** is **Off**, or when memory is low. If the highlight does not appear within about 5 seconds, the sound starts without it. If the speaker or the headphones do not come up, a message says why, for example **… not found. Turn the headphones on and bring them close, then press Play.**, and reading that had started pauses until you resume it. The control center card shows a shorter form, such as **… not found**. If reading cannot start at all, a message says why at once, and a playing audiobook keeps playing. If there is not enough memory to start, a message says so and reading does not start.
- **Following the speech**: The sentence being spoken is underlined (or shaded; see **Highlight** below), and the page turns once the speech reaches the next page. Turning pages yourself only moves the view: reading goes on where it was. **Go to Reading Position** in the Reader Menu goes back to the sentence being read, and the view follows the speech again; so does turning back to that page yourself. Reading does not pause when the highlight or the page turns cannot keep up. When memory runs low, for example while a new chapter is laid out, the highlight and the page turns wait, and every few seconds they jump to the sentence being read now, so some sentences are not highlighted. When memory is very low, they wait until there is more. They follow the speech as before once memory is back.
- **Other screens**: Reading continues while the Reader Menu, the control center, the chapter list or another screen opened from the book is on top. When you return, the page catches up with the speech. Leaving the book stops reading. If the next chapter has not been laid out yet, reading waits at the end of the current one until the book's page is shown again and the view is on the sentence being read (use **Go to Reading Position** if you turned away). When memory is low, this wait can last a few seconds longer, and when it is very low, until there is more.
- **Control center**: Swipe down from the top edge. When it opens, it shows the read-aloud card while reading aloud, and in an open EPUB book while no audiobook is open. While an audiobook is open, also paused, it shows the audiobook card instead: start reading aloud from the **Read Aloud** or **Book narration** panel in the Reader Menu, which asks first. During a session the card names it, **Read Aloud** or **Book narration**, and shows whether it is playing and the speed. While the audio output is being set up, or after it failed, it shows that step or the reason instead. With nothing reading, it shows **Listen to this book** and **Not playing**. Below it are previous paragraph, play/pause (also **Confirm** on a board without a frontlight, such as the E-Ink 4) and next paragraph. Previous paragraph goes to the start of the current paragraph, or to the one before while the first sentence of a paragraph is being read; it stays in the current chapter. Next paragraph also moves into the next chapter. **×** on the card stops reading and unloads the voice; play starts again at the page shown. When nothing reads, play starts the feature started last in this book, else the book's narration when it can play, else the voice. A narration that can no longer play gives way to the voice here. The volume slider below the card sets the read-aloud volume too.
- **Read Aloud panel settings**: **Voice** (**Auto** picks English or Vietnamese from the book's language, or choose English, Vietnamese or Vietnamese + English); **Voice size** (S or M); **Speed method** and **CPU cores**, two technical options that change how the speed is reached and how much of the processor the voice uses (Sonic and 2 cores are the defaults); **Speed** (0.75× to 2×; 1× is a little faster than the voices' natural pace); **Highlight** (Underline, Light shade, Medium shade, Dark shade or Off). A change to the voice, size, method, speed or cores while the voice reads starts again at the sentence being read when the panel closes. Settings saved before the panels carry over; the narration starts with the voice's speed and highlight.
- **Books with their own narration**: An EPUB 3 book with Media Overlays (for example, one made with the focus-readalong tool) holds a recording of the book and the time of each sentence in it. **Book narration** plays this recording, so no voice file is needed for it. The highlight, the page turns, the paragraph buttons and the speed work as with a voice; 1× is the narrator's own pace. Chapters without narration are skipped. Its panel, **Book narration**, shows **Narration: EPUB 3 Media Overlay**, the narrator and the length when the book gives them, the audio format and how many chapters are narrated, then its own speed and highlight. A change to its speed while it reads starts again at the sentence being read when the panel closes. The audio must be MP3 or AAC (M4A or M4B) stored uncompressed in the book, as focus-readalong stores it. For other audio (such as Opus or raw AAC), a protected book, audio missing from the book, or a book without narration, the **Narration** row says why and the panel has no **Start**; **Read Aloud** can still read the book with a voice. A voice never takes over by itself. If the recording cannot be played once reading has started, reading stops with a message; when the message says that the audio format is not supported, the narration panel offers no **Start** again until the book is closed. In a single long MP3 file, a start or skip beyond the part already played first reads the file up to that point, which can take several seconds. Much further on (more than about 35 minutes of 64 kb/s audio), it uses the file's own seek table instead, and the highlight can then be a few seconds early or late.
- **Screen**: Each highlighted sentence is a quick screen update. While less than about 1.5 seconds of speech is ready (mostly at high speeds, with the M voice or with 1 CPU core), the highlight waits and moves once more is ready or with the next page. It can then stay on an earlier sentence or pass over one. On the Metalio E-Ink 4 Plus this keeps highlight repaints from interrupting the voice; on the E-Ink 4 it mostly delays the highlight. If sentences are passed over often, a message says so at the next pause, or when reading ends while the page is shown, and suggests a lower speed, or voice size **S** for an **M** voice. It shows once for each voice and speed until the device restarts. Resuming closes it. On the Plus, the highlight does not move on a page with a picture, because each move would draw the whole page again: it stays on the sentence shown when the page was drawn. A page turn, previous or next paragraph, or a pause (with the clean refresh below) shows the sentence being read. When reading pauses or stops after the highlight has moved on a page, that page gets one clean refresh (a short black flash), so no ghost image is left on screen.
- **Audiobooks**: Read aloud and an audiobook never play together. Starting read aloud closes the audiobook, and playing an audiobook stops read aloud.
- **Battery**: The device does not sleep on its own while reading aloud; after three hours without a button press or touch, reading pauses so it can.
- **Unexpected restarts**: A restart or power loss while reading aloud is reported as described under [Audiobooks](#39-audiobooks-echopoint).

---

### 3.11 Games (EchoPoint)

EchoPoint for the Metalio E-Ink 4 has five puzzle and card games: Sudoku, Minesweeper, 2048, Solitaire and Nonogram. They are also part of EchoPoint for the Metalio E-Ink 4 Plus. CrossPoint firmware does not have them.

- **Opening a game**: Choose **Games** on the Home screen (with the **Cover Grid** theme, the game controller tab), then a game. The games are played by touch.
- **Leaving and resuming**: The back button in the header, or a swipe right from the left edge, returns to the games list. Each game is saved when you leave it, go Home or the device sleeps, and continues where you left it next time. Saves are in `/.crosspoint/games/` on the SD card.
- **New game**: **New** starts a new game and asks for the difficulty or size where the game has one. When a game ends, a message offers a new game; **Close** keeps the finished board on screen.
- **Sudoku**: Tap a cell, then a digit. Tapping the digit the cell already holds clears it, as does **Erase**. With **Notes** on, digits are added to or removed from an empty cell's pencil marks. Given digits are bold, and a bar under a digit marks a clash in its row, column or box. Easy, Medium and Hard puzzles each have exactly one solution.
- **Minesweeper**: Tap a cell to open it; the first cell you open is never a mine. Long-press a cell, or tap it with **Flag** on, to place or remove a flag. Tapping an opened number whose flags are all placed opens the cells around it. The header shows the mines left. The grid fills the screen in the orientation used when the game started.
- **2048**: Swipe to slide the tiles; equal tiles merge. Darker tiles hold larger numbers. Reaching 2048 shows a message, and you can play on. Here a swipe from the left edge moves the tiles, so leave with the header's back button.
- **Solitaire** (Klondike): Tap the stock (top left) to turn over cards; when it is empty, a tap turns the waste back into the stock. Tap a card, or the first card of a run, to pick it up (it turns gray), then tap the column or foundation to move it to. Tap a picked top card again to send it to its foundation. Spades and clubs are solid, hearts and diamonds outlined. **New** offers Draw 1 or Draw 3.
- **Nonogram**: The numbers beside each row and above each column give the lengths of its runs of filled cells, in order. With **Fill** selected a tap fills a cell; with **Cross** selected it marks a cell as empty. Tap again to clear. Sizes are 5 x 5 and 10 x 10. Puzzles are usually solvable one line at a time, without guessing, and any filling that matches all the numbers counts as solved.

## 4. Reading Mode

Once you have opened a book, the button layout changes to facilitate reading.

### Page Turning

| Action            | Buttons                              |
| ----------------- | ------------------------------------ |
| **Previous Page** | Press **Left** _or_ **Side Up**    |
| **Next Page**     | Press **Right** _or_ **Side Down** |

The role of the side buttons can be swapped in the **[Controls Settings](#363-controls)**.

If the **Short click** setting is set to "Page Turn", you can also turn to the next page by briefly pressing the Power button.

In EPUB books, page-turn presses made while the screen is still refreshing are remembered, up to four in either direction. When the screen is free they are applied together: the reader goes straight to the page you asked for and draws only that one. Four quick presses can therefore show as two screen updates, the first page and then a jump of three.

### Chapter Navigation

* **Next Chapter:** Press and **hold** the **Right** (or **Side Down**) button briefly, then release.
* **Previous Chapter:** Press and **hold** the **Left** (or **Side Up**) button briefly, then release.

This feature can be disabled in the **[Controls Settings](#363-controls)** to help avoid changing chapters by mistake.

### Auto Page Turn

Auto Page Turn automatically advances pages at a set interval, useful for hands-free reading. This feature can be enabled and configured from the **[Reader Menu](#5-reader-menu)** while reading an EPUB.

### Pinch to Change Font Size (Metalio E-Ink4-Plus only)

With touch reader controls on, spread two fingers apart on an EPUB page to step up to the next installed font size, or pinch them together to step down. The size is saved like the **Reader Font Size** setting.

### Tilt Page Turn (X3 only)

On the **Xteink X3**, the gyroscope can be used to turn pages by tilting the device. This feature is available in the Controls settings.

### Links and footnotes

Internal EPUB links include chapter links, cross-references, and footnotes. Tap a link on a touchscreen device, or choose "Links and Footnotes" from the Reader Menu to select a link. Press Back to return to the previous location.

If the device sleeps or you close the book after following a link, the book reopens on the page you were viewing. Back still returns you to where you followed the link. The reader keeps the three most recent return positions.

### Dictionary Lookup

Words on the current page can be looked up in an offline StarDict dictionary stored on the SD card. Copy a dictionary to the `/dictionaries/` folder, select it in **Settings → Reader → Dictionary**, then start a lookup by choosing **Look Up** in the **[Reader Menu](#5-reader-menu)** (or by holding **Confirm**, if the **Menu long press** setting in **[Controls Settings](#363-controls)** is set to "Dictionary"). Use **Left/Right** to highlight a word and press **Confirm** to show its definition.

See [docs/dictionary.md](docs/dictionary.md) for supported formats, setup, and where to find dictionaries.

### System Navigation

* **Return to Home:** Press the **Back** button to close the book and return to the **[Home](#31-home-screen)** screen.
* **Return to Browse Files:** Press and hold the **Back** button to close the book and return to the **[Browse Files](#33-browse-files-screen)** screen.
* **Reader Menu:** Press **Confirm** to open the **[Reader Menu](#5-reader-menu)**, which includes chapter navigation, reading options, and more.
* **Long-press Confirm (configurable):** Holding **Confirm** runs the function chosen by the **Menu long press** setting in **[Controls Settings](#363-controls)** — including bookmarks, KOReader Sync, dictionary lookup, or clipping selection. A short press always opens the Reader Menu.

### Supported Languages

CrossPoint renders text using the following Unicode character blocks, enabling support for a wide range of languages:

* **Latin Script (Basic, Supplement, Extended-A/B):** Covers English, German, French, Spanish, Portuguese, Italian, Dutch, Swedish, Norwegian, Danish, Finnish, Polish, Czech, Hungarian, Romanian, Slovak, Slovenian, Turkish, Catalan, and others.
* **Cyrillic Script (Standard and Extended):** Covers Russian, Ukrainian, Belarusian, Bulgarian, Serbian, Macedonian, Kazakh, Kyrgyz, Mongolian, and others.
* **Vietnamese:** Supported via extended Latin glyph coverage in the built-in reader fonts.

The UI includes Arabic and Hebrew (menus use built-in fonts with presentation-form coverage). Built-in **reader** fonts do not cover Chinese, Japanese, Korean, Arabic, Indic scripts (Hindi, Bengali, Tamil, ...), Greek, Hebrew, or Farsi for book text. **CJK, Hebrew, Arabic, Indic, Greek, and other extended scripts can be enabled for reading by installing custom SD card fonts** — see [Custom Fonts (SD Card)](#38-custom-fonts-sd-card). Devanagari, Bengali, Gurmukhi, Gujarati, Odia, Tamil, Telugu, Kannada, Malayalam and Sinhala text is fully shaped (conjuncts, reph and vowel-sign placement) with the matching `NotoSans…` or `NotoSerif…` download fonts; see [docs/sd-card-fonts.md](docs/sd-card-fonts.md#indic-scripts).

---

## 5. Reader Menu

Press **Confirm** while reading to open the Reader Menu. From here you can access reading utilities and navigation options without leaving the book.

The list menu remembers the selected entry while the book stays open. If that entry is no longer available, the cursor returns to the first entry. Closing the book resets the selection.

Available options include:

- **Select Chapter** – Open the table of contents to jump to a specific chapter (see [Chapter Selection](#51-chapter-selection) below).
- **Links and Footnotes** – Select an internal link on the current page. This option appears when the page contains links.
- **Look Up** – Select a word on the current page and show its dictionary definition (see [docs/dictionary.md](docs/dictionary.md)). Requires a dictionary to be selected in **Settings → Reader → Dictionary**.
- **Bluetooth Page Turner** – Toggle Bluetooth for the saved remote. This entry appears after pairing a remote in **Settings → Connectivity → Bluetooth Page Turner** and disappears if that selected remote is forgotten.
- **Create Clipping** – Select a range of text on the current page and save it as a highlighted clipping.
- **View Clippings** – Open this book's saved clippings *(shown after the first clipping is saved)*.
- **Reading Orientation** – Cycle through screen orientations without leaving the reader.
- **Auto Turn (Pages Per Minute)** – Cycle through automatic page turn speed options for hands-free reading.
- **Go to %** – Jump to a specific position in the book by percentage.
- **Take screenshot** – Save a screenshot of the current page to the `screenshots/` folder.
- **Show page as QR** – Display a QR code encoding the current reading position.
- **Go Home** – Close the book and return to the Home screen.
- **Sync Progress** – Push or pull reading progress with a KOReader sync server (see [KOReader Sync Quick Setup](#367-koreader-sync-quick-setup)). This entry appears when sync credentials are saved or an enabled plugin subscribes to device events. Without sync credentials, it connects to Wi-Fi to send queued plugin events.
- **Delete Book Cache** – Clear the cached layout data for the current book, forcing a re-index on next open.
- **Read Aloud** / **Book narration** – Open the panel that starts, pauses, resumes or stops reading the book aloud with a voice or with the book's own narration, and holds its settings (EchoPoint; see [Read Aloud](#310-read-aloud-echopoint)).
- **Go to Reading Position** – Go back to the sentence being read aloud *(shown while reading aloud after you turned away from it)*.

Press **Back** at any time to close the menu and return to your current page.

### 5.1 Chapter Selection

Accessible by selecting **Chapters** from the Reader Menu.

1. Use **Left** (or **Side Up**), or **Right** (or **Side Down**) to highlight the desired chapter.
2. Press **Confirm** to jump to that chapter.
3. *Alternatively, press **Back** to cancel and return to your current page.*

---

### 5.2 Bookmarks

Bookmarks can be created to quickly save and restore your place in a book.

To create a bookmark, hold **Confirm** for about half a second while inside a book. A popup will appear letting you know a bookmark was created. The popup message will automatically disappear in a couple of seconds.

To open bookmarks, press **Confirm** while inside a book. Then navigate to the **Bookmarks** menu. Bookmarks can be opened by navigating to them and pressing **Confirm**, which will redirect you to that place in the book. You can delete bookmarks by holding **Confirm** for about 0.7 seconds, and then pressing **Confirm** again to confirm deletion, or **Back** to cancel.

Bookmarks are stored in the `.crosspoint/bookmarks` folder in the JSON format.

### 5.3 Clippings and Highlights

Select **Create Clipping** from the Reader Menu, move to the first word, and press **Confirm**. Move to the last word and press **Select** again to choose **Look Up**, **Clip**, or **Bookmark**. **Back** closes that popup without losing the selection. On touch devices, press and hold a word in the reader to select it. Drag either selection handle to adjust the range, then tap **Look Up**, **Clip**, or **Bookmark** above it. Hold the ending handle at the bottom edge or over the final word for one second to extend onto the next preloaded page. Selection covers up to three pages in the same chapter, subject to the 240 selectable-word limit. The toolbar overlays the page without shifting the text. Releasing a handle keeps the selection open; tapping outside the text dismisses it. **Look Up** searches the selected text in your dictionary; **Bookmark** toggles the bookmark on the selection’s final page. Saved ranges with source offsets remain highlighted after changes to font, spacing, orientation, or pagination. Ranges without source offsets can only be highlighted when their saved layout still matches. Press and hold highlighted text to remove that clipping; its deletion is sent on the next manual sync when **Sync Clippings** is enabled.

Select **View Clippings** to browse saved excerpts for the current book. Press **Confirm** to choose **Open** or **Go to Passage**, or hold **Confirm** for about 0.7 seconds to delete it. **Go to Passage** uses the saved text offset and is available for new, source-anchored clippings. Older clippings can still be read or deleted. Touch devices can open a clipping with a tap or delete it with a long press.

Each book can store up to **1,024 clippings on ESP32-S3 devices** or **256 on ESP32-C3 devices**. These limits also apply to clippings downloaded through sync.

The structured clipping store under `.crosspoint/clippings` keeps up to **4 KiB of UTF-8 text per clipping**. Longer selections must be shortened before saving. CrossPoint also appends up to **2,000 UTF-8 bytes** of each saved excerpt to `My Clippings.txt` in the root of the SD card, using Kindle-compatible formatting. If that export fails, the clipping remains saved and the message reports the export failure.

Local book and folder moves carry clipping data with them. Deleting a local book removes its local clipping data; it does not delete already synced server copies or historical entries in `My Clippings.txt`. Deleting an individual clipping likewise leaves the text export untouched, but queues its server deletion for the next enabled manual sync. `My Clippings.txt` is an independent append-only export, not the source used to restore or sync highlights.

## 6. Current Limitations & Roadmap

Please note that this firmware is currently in active development. The following features are **not yet supported** but are planned for future updates:

* **Cover Images:** Large cover images embedded into EPUB require several seconds (~10s for ~2000 pixel tall image) to convert for sleep screen and home screen thumbnail. Consider optimizing the EPUB with e.g. https://github.com/bigbag/epub-to-xtc-converter to speed this up.
* **Image Support:** Most JPG, PNG and non-interlaced GIF images in EPUBs render correctly, including book covers. Animated GIFs show only the first frame. Interlaced GIFs are not supported and use an outlined image placeholder.

---

## 7. Troubleshooting Issues & Escaping Bootloop

If an issue or crash is encountered while using Crosspoint, feel free to raise an issue ticket and attach the logs.

**Crash reports on SD card:** After a crash, CrossPoint automatically saves a crash report to the SD card (no USB connection needed). Check the root of the SD card for a crash log file and include it with any bug report.

**Serial monitor logs:** For more detailed debugging, connect the device to a computer and run the custom debugging monitor script (requires Python 3 with `pyserial`, `colorama`, and `matplotlib`; install via `pip3 install pyserial colorama matplotlib`):

```
python3 scripts/debugging_monitor.py
```

The script auto-detects the serial port. You can also specify one explicitly:

```
python3 scripts/debugging_monitor.py /dev/ttyACM0        # Linux
python3 scripts/debugging_monitor.py /dev/tty.usbmodem1  # macOS
python3 scripts/debugging_monitor.py COM7                # Windows
```

**Features:**

- Color-coded log output by category (errors, memory, display, EPUB parsing, etc.)
- Live memory usage graph (free RAM, total RAM, max contiguous allocation) updated every second
- Interactive command prompt — type a command and press Enter to send it to the device
- Screenshot capture — saves the current display to `screenshot.bmp` when triggered by the device

**Options:**

| Option               | Description                                               |
| -------------------- | --------------------------------------------------------- |
| `--baud RATE`        | Baud rate (default: 115200)                               |
| `--filter KEYWORD`   | Show only lines containing the keyword (case-insensitive) |
| `--suppress KEYWORD` | Hide lines containing the keyword (case-insensitive)      |

**Examples:**

```
# Show only memory-related log lines
python3 scripts/debugging_monitor.py --filter MEM

# Hide noisy SD card log lines
python3 scripts/debugging_monitor.py --suppress "[SD]"
```

Press **Ctrl-C** or close the graph window to exit.

If the device is stuck in a bootloop, press and release the Reset button. Then, press and hold on to the configured Back button and the Power Button to boot to the Home Screen.

There can be issues with broken cache or config. In this case, delete the `.crosspoint` directory on your SD card (or consider deleting only `settings.json`, `state.json`, or `epub_*` cache directories in the `.crosspoint/` folder).
