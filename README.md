# RSVP Reader (LilyGO T-Display-S3 Touch)

A pocket speed-reader. It shows one word at a time with a red focus letter that stays put, so your eyes don't move. When you want to see the text around your place, **Page mode** shows the same book as ordinary pages. Books come from DRM-free EPUB (or .txt) files that you upload over Wi-Fi from your phone or PC.

Hardware: LilyGO T-Display-S3 **touch** version (ESP32-S3R8, 16 MB flash, 8 MB PSRAM, 1.9" 170x320 ST7789, CST816 touch) and a 3.7 V 1000 mAh LiPo with a JST 1.25 mm plug.

> **Battery polarity:** before you plug the battery in, check that its red wire lines up with the **+** mark next to the board's battery socket. Cheap LiPo leads are sometimes wired the opposite way, and a reversed battery can destroy the charger chip. If they don't match, swap the pins in the plug (lift the small plastic tabs) or use a different lead.

A 3D printed pocket case (Bambu Lab A1 mini, 3MF files) is in [`case/`](case/README.md).

A one-page printed quick guide for whoever uses the reader (buttons, touch, menu, adding books, power) is in [`docs/quick-guide/`](docs/quick-guide/README.md).

## Build and flash

You need PlatformIO: either the VS Code extension or PlatformIO Core (`pip install platformio`).

```
cd RSVP-Reader
pio run                 # compile
pio run -t upload       # flash over USB-C
pio device monitor      # optional: serial log at 115200
```

- The first build downloads the ESP32 toolchain and libraries, which takes a few minutes.
- If the upload can't find the board or fails to connect, put it in download mode: **hold BOOT, press and release RST, then release BOOT**. Run the upload again, then press RST once it finishes.
- There is no `data/` folder, so `pio run -t uploadfs` is **not** needed. The upload web page is built into the firmware. Books go into the LittleFS partition, which formats itself on first boot.
- Partition table (`partitions_16MB_littlefs.csv`): 4 MB app and about 11.9 MB of LittleFS for books.

## First use

1. Power on. With no books yet, the menu opens and says *Add a book with Wi-Fi upload*.
2. Choose **Wi-Fi upload**.
   - If you have saved a home Wi-Fi network (see below), the reader joins it and shows its address, plus a QR code that opens the page.
   - Otherwise it starts its own hotspot, **RSVP-Reader**, protected with a password that is generated once for your reader and shown on its screen. The password is eight lowercase letters that read as syllables, such as `tamobiru`, so it is quick to type. Scan the QR code with your phone's camera to join, or join by hand with the name and password shown. If your phone warns about "no internet", stay connected.
3. Open the address shown on the screen, usually **http://192.168.4.1** in hotspot mode (http://rsvp-reader.local also works on most devices).
4. Pick one or more `.epub` or `.txt` files and tap **Convert & upload**. Your browser unzips the EPUB, follows the spine and table of contents, strips the HTML, and uploads only clean text plus a chapter index. The page works offline (JSZip is built in, not loaded from the internet).
5. The page also lists the books on the reader (with % read) and can delete them. It can also save a Wi-Fi network name and password, so next time the reader joins your network instead of making a hotspot.
6. **Hold either button** to leave Wi-Fi mode (taps and short presses are ignored so a stray touch cannot drop the connection mid-upload). The Library opens; tap a book to start. If the page is not used for 10 minutes, Wi-Fi mode closes by itself.

Limits: up to 3 MB of plain text per book (about 500,000 words), which covers nearly any novel. Fonts are ASCII only, so the page converts curly quotes, dashes, and accented letters to plain equivalents.

## Controls

The reader is held with the two buttons and the USB port on the left. The tables below call the buttons by what they do:

- **PLAY** is **KEY (IO14)**, the lower button (a dot on the case). It plays and pauses, and it is the only button that wakes the reader.
- **BACK** is **BOOT (IO0)**, the upper button (a ring on the case). It rewinds and opens the menu.

**Settings > Device settings > Swap buttons** exchanges the two jobs, so the upper button becomes PLAY; KEY still does the waking. **Flip screen**, in the same place, rotates the display 180° for holding the reader with the buttons on the right, where KEY is the upper button. The hints on the screen ("Press the bottom button to wake") follow both settings.

The touch glass also has a **home key**: the small circle just past the end of the display, at the USB end, between the two buttons. A short tap on it means Back (or Menu, from the paused reader). A brush or a thumb resting on it is ignored.

**While the words are running**

Touch is deliberately almost inert here, so holding the reader cannot interrupt you.

| Action | What it does |
|---|---|
| PLAY | Pause (to the sentence, or to the page: see Page mode) |
| PLAY, hold | Add a bookmark at the current word |
| BACK | Back one sentence (twice quickly = previous sentence) |
| BACK, hold | Pause and open the menu |
| Swipe up / down | Faster / slower (25 wpm steps, 100 to 1000 wpm) |
| Anything else on the screen | Nothing |

To make the screen completely inert while playing, set `TOUCH_SPEED_WHILE_PLAYING` to 0 in `src/config.h`.

**While paused**

The paused screen shows the surrounding sentence (current word in red), chapter, % read, minutes left at your current speed, and the WPM.

| Action | What it does |
|---|---|
| PLAY | Play |
| PLAY, hold | Add a bookmark |
| BACK | Back one sentence |
| BACK, hold, or the home key, or the menu button (three bars, top left) | Open the menu |
| The add-bookmark button (a plus and a ribbon, top right), or touch and hold the text | Add a bookmark |
| The page button (a sheet of text, beside the menu button) | Page mode |
| Swipe up / down | Faster / slower |
| Swipe left / right | Back one sentence / forward one sentence |
| Tap the text | Nothing (play and pause are on the KEY button) |

A thin progress bar runs along the bottom edge, with small gaps marking chapter starts. After any pause, the first few words come a little slower, then ramp up to full speed. The reader also pauses longer on long words, commas, sentence ends, and paragraph breaks. A word too long for the chosen size is shown smaller so it still fits with its focus letter on the mark.

**Page mode**

The paused book as ordinary pages: only the text and the progress bar. It shares one place with the one-word reader. The place is a word, not a page number, so it is the same in both and survives a change of text size.

| Action | What it does |
|---|---|
| PLAY, or swipe left | Next page |
| BACK, or swipe right | Previous page |
| PLAY, hold | Read on from this page one word at a time. Pausing brings you back to the page, with the word you stopped on in red |
| BACK, hold, or the home key | Open the menu |
| Tap anywhere | Show the chapter, the page number within it, % read and the battery for a few seconds |
| Touch and hold | Bookmark this page (a ribbon shows in the top right corner) |

- **Getting in and out:** the page button on the paused screen, or **Menu > Read as pages**. **Menu > Read word by word** goes back. Each book remembers which mode it was in.
- **Settings > When paused: Page** makes every pause land on the page, so the buttons alone take you from words to page and back: tap PLAY to pause onto the page, hold it to carry on.
- **Settings > Page text:** Large is seven lines, about 35 words a page; Small is eight lines, about 50.
- Taps never turn a page, on purpose: page turns are on the buttons (and on a full sideways swipe). The swipe directions are the usual e-reader ones, which is the opposite of the paused screen's "swipe left = back a sentence".
- Reading on from a page starts at the page's first word, or at the red word if you have not turned since arriving.
- A chapter always starts on a fresh page. If it opens with its heading (a short first paragraph that is the chapter's title, or does not end like a sentence), the heading is drawn in amber.
- Not in Page mode: italics and bold (the reader stores plain text), highlights, search, and a time-left estimate. Stats count only words read one at a time.

**Menus** (Menu, Library, Chapters, Bookmarks, Settings, Stats)

Rows are finger-sized, three to a screen. A row lights up while your finger is on it and only acts when you lift without moving, so you can see what you are about to choose and slide away or keep holding to back out. Rows that only show information (Stats, About) do not light up. Short messages appear in the strip at the top of the screen.

| Action | What it does |
|---|---|
| Tap a row | Open / choose it |
| Drag up / down | Scroll (the list follows your finger) |
| "< Back", the home key, or swipe right | Back |
| BACK | Move the highlight to the next row that does something |
| PLAY | Choose the highlighted row |
| PLAY, hold | Back |

**Chapters and Bookmarks** jump to a place in the book. The menu then offers **Back to previous spot**, so a wrong pick costs nothing. Bookmarks lists each one with its first words, % read and chapter. To delete one, tap the button with the red X at the end of its row and then **Delete?** to confirm (with buttons: hold BACK twice).

**Settings** opens the reader settings:
- Speed: tap **-** or **+**.
- Word size: Small, Medium, or Large (the one-word reader).
- When paused: Sentence (default) or Page.
- Page text: Small or Large (Page mode).
- Device settings, which holds the rest:
  - Brightness.
  - Auto-sleep: 1, 2, 5, 10, or 30 minutes, or Never. The default is 5 minutes.
  - Flip screen and Swap buttons.
  - Saved Wi-Fi network and Forget Wi-Fi.
  - About: one screen with the firmware version, build number and commit, the versions of the libraries and touch chip, storage used, and the reading-screen CPU speed with the time one word takes to draw.

**Stats:** total words read, reading time, average WPM, this session, this book. Reset stats needs a confirming second tap.

## Power

- Battery level appears top-right. With a USB cable in, the icon changes to a battery with a green bolt through it, and "Charging" shows for a moment when the cable goes in; pulling the cable shows "On battery" and the level. The reader notices a cable within about 3 seconds.
- What that icon can and can't tell you: the board gives the processor no charge-status signal. The battery pin just reads the USB rail while a cable is in. So the bolt means "on USB power, and the charger is looking after the cell". The reader can't tell charging from full, can't show the level until the cable is out, and can't tell whether a battery is fitted at all. Auto-sleep still applies on USB; the cell keeps charging while the reader sleeps.
- Your position saves every 30 seconds while reading or turning pages, whenever you pause, and before sleep. Each book keeps its own place and bookmarks.
- **Auto-sleep:** after the idle time set in Device settings (not while playing, and not in Wi-Fi mode; in Page mode the time counts from the last page turn), it saves and goes into deep sleep with the screen powered off. **Press the KEY (IO14) button to wake**: the lower button as the reader is normally held, and the screen says which before it sleeps. The menu opens with *Continue reading* highlighted. You can also choose **Menu > Sleep now**.
- **Wi-Fi and CPU speed:** the Wi-Fi radio is off except on the Wi-Fi upload screen. The reading screen runs the processor at a third of its full speed (`CPU_MHZ_READING` in `src/config.h`); menus, opening a book and Wi-Fi run at full speed. About shows the reading speed in use and how long one word takes to draw.
- **Low battery:** below about 3.2 V the reader saves and sleeps on its own rather than run the cell flat, in Wi-Fi mode as well.
- The BOOT button can't wake it, on purpose: holding BOOT during a wake could drop the chip into download mode.
- **KEY held down at sleep** (something pressing it in a pocket, or a case button pad that sits proud): after 3 seconds the reader sleeps anyway with the screen off. While KEY stays down it stays asleep, and it does not wake on a timer. Once KEY is let go, the next press wakes it as usual.

## Versions

**About** (Settings > Device settings > About) and the upload page show which build is running, for example `1.2.0 build 18 (a1b2c3d)`.

- `1.2.0` is the release version. Change `FW_VERSION` in `src/config.h` by hand when you make a release.
- `build 18` is the number of commits on the branch you built from, so it goes up by one with every commit without anyone touching it.
- `a1b2c3d` is the commit. A `+` in About (or "modified" on the upload page) means the build included changes that were not committed.

`scripts/version.py` reads these from git on every build. A copy of the source without git history (a downloaded zip) shows build 0.

## Security notes

- The upload page and its API are only reachable while the Wi-Fi upload screen is open, and that screen closes itself after 10 minutes without a request.
- The hotspot uses WPA2 with a password unique to your reader, so what you type into the page (including a home Wi-Fi password) is not sent in the clear.
- That password is short and simple on purpose, so it is easy to type. It keeps neighbours and passers-by off the hotspot. It will not stop someone within radio range who records your phone joining and then tries every combination on a computer, which takes minutes for a password this simple; they could then read what was sent, including a home Wi-Fi password typed into the page. If that matters where you use the reader, set `AP_PASSWORD` in `src/config.h` to a longer password of your own (the QR code still saves typing it on a phone), or save your home Wi-Fi from a place you trust.
- The page's API has no login. On the hotspot the Wi-Fi password is the gate. On a home network, anything on that network can reach it while the upload screen is open. Requests that another website tells your browser to send are refused, and the API only answers when it is addressed by the reader's own address or by `rsvp-reader.local`.
- A saved home Wi-Fi password is stored in the reader's flash without encryption. Someone holding the reader and a USB cable could read it out. If that matters to you, save a guest or IoT network instead of your main one, or use hotspot mode only.

## Project layout

```
platformio.ini                  build config (espressif32 6.5.0, Arduino, LovyanGFX, ArduinoJson)
partitions_16MB_littlefs.csv    4 MB app + ~11.9 MB LittleFS
boards/lilygo-t-display-s3.json board definition from LilyGO's official repo
src/config.h                    pins, touch and reader tuning, limits, release version
src/lgfx_tdisplay.h             LovyanGFX display setup (i8080 8-bit bus)
src/main.cpp                    UI, reader engine, buttons, sleep
src/gesture.cpp                 touch report validation and gesture recogniser (no hardware code)
src/paginate.cpp                Page mode: line and page breaks (no hardware code)
src/appass.h                    hotspot password generator (no hardware code)
src/touch.cpp                   CST816 (and early CST328) touch driver
src/storage.cpp                 LittleFS books, positions, bookmarks; settings/stats in NVS
src/web.cpp                     Wi-Fi upload mode and HTTP API
web/index.html                  upload page source (edit this)
web/jszip.min.js                JSZip 3.10.1 (MIT), inlined into the page at build time
scripts/embed_web.py            pre-build step: inline + gzip page -> src/web_index.h
scripts/version.py              pre-build step: build number and commit -> src/build_info.h
test/test_gesture/              unit tests for the touch logic (run on a PC)
test/test_appass/               unit tests for the hotspot password generator
test/test_paginate/             unit tests for Page mode's layout
sim/                            PC simulator: scripted input, behaviour checks, screenshots
```

`src/web_index.h` and `src/build_info.h` are generated on every build and are not kept in git.

HTTP API used by the page: `GET /api/info`, `GET /api/books`, `POST /api/upload?id=&kind=txt|json&size=` (multipart), `POST /api/delete?id=`, `POST /api/wifi` (ssid, pass). A book is uploaded as its text and then its index; the reader keeps the new text aside and swaps both in together when the index arrives, so a failed upload never damages the copy already there.

Storage format: `/b/<id>.txt` holds words separated by spaces with one paragraph per line. `/b/<id>.json` holds title, author, word count, and chapters as `[title, wordIndex]`. `/s/<id>.json` holds the position, bookmarks, the previous spot, and whether the book is in Page mode. Files are written under a temporary name and renamed into place. At start-up the reader clears out anything an interrupted upload or save left behind.

## Testing without the board

Two checks run on a PC, so most changes can be tried before flashing.

```
pio test -e native      # unit tests: touch validation, gestures, hotspot password, page layout
sim/run.sh              # simulator: needs g++ and python3 with Pillow
```

The simulator compiles the real `main.cpp`, `gesture.cpp`, `paginate.cpp` and `storage.cpp` against small stand-ins for the hardware (`sim/stubs/`), drives them with scripted touches and button presses on a simulated clock, prints pass/fail checks, and writes a screenshot of every screen to `sim/out/`. Edit the script in `sim/sim.cpp` to cover something new. The touch driver itself (`touch.cpp`) and the web server (`web.cpp`) need the real hardware and are not covered.

## Tuning on your board

- **Touch.** Set `TOUCH_TRACE` to 1 in `src/config.h` and open the serial monitor: every raw sample and every recognised gesture is printed. Use it to check the orientation (`TOUCH_SWAP_XY` / `TOUCH_INVERT_X` / `TOUCH_INVERT_Y`) and to adjust the gesture thresholds next to them (tap slop, swipe distances, minimum tap time). Touching the home key should print `home` with raw coordinates near 85, 360.
- **Which button is PLAY.** Use Swap buttons to move it to the upper button. The hints on the screen work out top and bottom in `keyIsTop()` and `playIsTop()` in `src/main.cpp`.
- **Page mode text.** The two sizes (font, line height, lines a page) are `PAGE_STYLES` in `src/main.cpp`.
- **Battery % curve.** It is a rough LiPo table; adjust it in `batteryPct()`. The low-battery cutoff is `BAT_CUTOFF_MV` in `src/config.h`.
- **Display colours and offset.** If colours look inverted or the image is shifted, check `invert` / `offset_x` in `src/lgfx_tdisplay.h`.
