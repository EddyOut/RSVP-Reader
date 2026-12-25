# Printed quick guide

A one-page user guide for whoever ends up holding the reader: what the buttons and
the touch screen do in each mode, the menu, adding books over Wi-Fi, charging and
sleep. US Letter, portrait.

The sheet calls the buttons TOP and BOTTOM, the same words the reader's screen
uses in its hints. The dot and ring moulded into the case's buttons are too faint
to point people at, so the sheet does not mention them.

There are two sheets, because which button starts and pauses reading depends on
the reader's **Swap buttons** setting. Print the one that matches the reader:

| File | Reading starts and pauses on | Swap buttons |
|---|---|---|
| `rsvp-reader-quick-guide-play-bottom.pdf` | the bottom button | Off, the default |
| `rsvp-reader-quick-guide-play-top.pdf` | the top button | On |

Both assume the reader is held the way the case label reads: buttons and USB port
on the left, Flip screen off. Held that way the bottom button is KEY, the only one
that can wake the reader, whichever sheet you print.

Print at 100% ("actual size"), not "fit to page". Nothing is closer than 0.3 in to
the paper edge.

## Rebuilding

The screens on the sheet are simulator screenshots, so run the simulator first.

```
sim/run.sh
npm install --prefix /tmp/fonts @fontsource/literata
python3 docs/quick-guide/build.py --literata /tmp/fonts/node_modules/@fontsource/literata/files
```

`build.py` fills `guide.template.html` once per sheet, writes the filled-in HTML
to `build/` (not committed: it has the fonts inlined) and prints it to PDF with
headless Chromium through Playwright. It stops with an error if the content no
longer fits the page. It also needs Pillow, and the Inter Display and JetBrains
Mono fonts installed; missing fonts fall back and are reported.

- The drawing of the reader is to scale (1.25 x life size) from the dimensions in
  `case/rsvp_case.py`.
- The Wi-Fi screenshot's code is redrawn as a pattern that cannot be scanned. The
  simulator's code carries the simulator's password, and each reader has its own.
- The firmware version in the footer is read from `src/config.h`.
- `design-brief.md` records the type, colour and layout decisions.
