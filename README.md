# RSVP Reader (LilyGO T-Display-S3 Touch)

A pocket speed-reader. It shows one word at a time with a red focus letter that stays put, so your eyes don't move. Books come from DRM-free EPUB (or .txt) files that you upload over Wi-Fi from your phone or PC.

Hardware: LilyGO T-Display-S3 **touch** version (ESP32-S3R8, 16 MB flash, 8 MB PSRAM, 1.9" 170x320 ST7789, CST816 touch) and a 3.7 V 1000 mAh LiPo with a JST 1.25 mm plug.

> **Battery polarity:** before you plug the battery in, check that its red wire lines up with the **+** mark next to the board's battery socket. Cheap LiPo leads are sometimes wired the opposite way, and a reversed battery can destroy the charger chip. If they don't match, swap the pins in the plug (lift the small plastic tabs) or use a different lead.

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
   - If you have saved a home Wi-Fi network (see below), the reader joins it and shows its IP address.
   - Otherwise it starts its own hotspot. On your phone or PC, join the open Wi-Fi network **RSVP-Reader**. If your phone warns about "no internet", stay connected.
3. Open the address shown on the screen, usually **http://192.168.4.1** in hotspot mode (http://rsvp-reader.local also works on most devices).
4. Pick one or more `.epub` or `.txt` files and tap **Convert & upload**. Your browser unzips the EPUB, follows the spine and table of contents, strips the HTML, and uploads only clean text plus a chapter index. The page works offline (JSZip is built in, not loaded from the internet).
5. The page also lists the books on the reader (with % read) and can delete them. It can also save a Wi-Fi network name and password, so next time the reader joins your network instead of making a hotspot.
6. Tap the screen or press a button to leave Wi-Fi mode. The Library opens; tap a book to start.

Limits: up to 3 MB of plain text per book (about 500,000 words), which covers nearly any novel. Fonts are ASCII only, so the page converts curly quotes, dashes, and accented letters to plain equivalents.

## Controls

"Top" and "bottom" button: **KEY (IO14)** is play/pause and **BOOT (IO0)** is rewind. If they feel upside down in your case, use **Settings > Swap buttons**. **Settings > Flip screen** rotates the display 180°.

**While reading**

| Action | What it does |
|---|---|
| Top button (KEY) | Play / pause |
| Top button, hold | Add a bookmark at the current word |
| Bottom button (BOOT) | Back one sentence (twice quickly = previous sentence) |
| Bottom button, hold | Pause and open the menu |
| Tap screen | Pause (while playing) / play (while paused) |
| Swipe up / down | Faster / slower (25 wpm steps, 100 to 1000 wpm) |
| Swipe left / right | Back one sentence / forward one sentence |
| Touch and hold | Add a bookmark |

**Paused screen:** the surrounding sentence (current word in red), chapter, % read, minutes left at your current speed, and the WPM. It has two touch buttons along the top: **Menu** and **+ Bookmark**.

A thin progress bar runs along the bottom edge, with small gaps marking chapter starts. After any pause, the first few words come a little slower, then ramp up to full speed. The reader also pauses longer on long words, commas, sentence ends, and paragraph breaks.

**Menus** (Menu, Library, Chapters, Bookmarks, Settings, Stats)

| Action | What it does |
|---|---|
| Tap a row | Open / choose it |
| Swipe up / down | Scroll |
| "< Back" or swipe right | Back |
| Bottom button | Move the highlight down |
| Top button | Choose the highlighted row |
| Top button, hold | Back |

**Bookmarks** lists each bookmark with % read, chapter, and its first few words. Tap a row to jump there. To delete one, tap the red **X** and then tap **Delete?** to confirm (with buttons: hold the bottom button twice).

**Settings:**
- Speed: tap the left half for −25 wpm, the right half for +25.
- Word size: Small, Medium, or Large.
- Auto-sleep: 1, 2, 5, 10, or 30 minutes, or Never.
- Brightness.
- Flip screen and Swap buttons.
- Saved Wi-Fi network and Forget Wi-Fi.
- Touch test.
- About.

**Stats:** total words read, reading time, average WPM, this session, this book. Reset stats needs a confirming second tap.

## Power

- Battery level appears top-right. It shows "USB" when the board runs from USB with no battery, or while it charges.
- Your position saves every 30 seconds while reading, whenever you pause, and before sleep. Each book keeps its own place and bookmarks.
- **Auto-sleep:** after the idle time set in Settings (not while playing, and not in Wi-Fi mode), it saves and goes into deep sleep with the screen powered off. **Press the KEY (IO14) button to wake.** It reopens your book where you left off. You can also choose **Menu > Sleep now**.
- The BOOT button can't wake it, on purpose: holding BOOT during a wake could drop the chip into download mode.

## Project layout

```
platformio.ini                  build config (espressif32 6.5.0, Arduino, LovyanGFX, ArduinoJson)
partitions_16MB_littlefs.csv    4 MB app + ~11.9 MB LittleFS
boards/lilygo-t-display-s3.json board definition from LilyGO's official repo
src/config.h                    pins (checked against LilyGO's pin_config.h), speeds, limits
src/lgfx_tdisplay.h             LovyanGFX display setup (i8080 8-bit bus)
src/main.cpp                    UI, reader engine, buttons/touch gestures, sleep
src/storage.cpp                 LittleFS books, positions, bookmarks; settings/stats in NVS
src/web.cpp                     Wi-Fi upload mode and HTTP API
src/touch.cpp                   CST816 (and early CST328) touch driver
web/index.html                  upload page source (edit this)
web/jszip.min.js                JSZip 3.10.1 (MIT), inlined into the page at build time
scripts/embed_web.py            pre-build step: inline + gzip page -> src/web_index.h
```

`src/web_index.h` is generated on every build from `web/`, so don't edit it by hand.

HTTP API used by the page: `GET /api/info`, `GET /api/books`, `POST /api/upload?id=&kind=txt|json&size=` (multipart), `POST /api/delete?id=`, `POST /api/wifi` (ssid, pass).

Storage format: `/b/<id>.txt` holds words separated by spaces with one paragraph per line. `/b/<id>.json` holds title, author, word count, and chapters as `[title, wordIndex]`. `/s/<id>.json` holds the position and bookmarks.

## Not yet tested on real hardware

The code compiles, but these points are still unconfirmed on the board:
- **Touch orientation.** If taps land in the wrong place, open **Settings > Touch test** and adjust `TOUCH_SWAP_XY` / `TOUCH_INVERT_X` / `TOUCH_INVERT_Y` in `src/config.h`.
- **Which physical button is "top".** Use Swap buttons if needed.
- **Battery % curve.** It is a rough LiPo table; adjust it in `batteryPct()`.
- **Display colours and offset.** If colours look inverted or the image is shifted, check `invert` / `offset_x` in `src/lgfx_tdisplay.h`.
