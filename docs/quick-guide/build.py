#!/usr/bin/env python3
"""Builds the printed quick guide: one US Letter page, as HTML and PDF.

    sim/run.sh                                   # screenshots into sim/out/
    python3 docs/quick-guide/build.py --literata <folder>   # writes the two PDFs beside this file

Two sheets are built, because which button is PLAY depends on the reader's
"Swap buttons" setting (see README.md here). Needs Pillow, Node with Playwright,
and these fonts: Inter Display Black, JetBrains Mono, and Literata. Literata is
read from --literata (the "files" folder of the @fontsource/literata npm
package). Without the fonts the page still builds, in fallback faces.
"""
import argparse, base64, os, random, re, subprocess, sys
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))

INK, RED, AMBER, GREEN, G2, G3 = "#1a1714", "#d92d20", "#e09a12", "#3d9a4b", "#ddd5c6", "#8a8274"

# Case and board geometry in mm, from case/rsvp_case.py. y runs along the reader
# from the USB end; x across it. As held (USB end and buttons on the left),
# +x is up, so BOOT (ring mark) is the upper button and KEY (dot mark) the lower.
OUT_Y0, OUT_Y1, OUT_X, CORNER_R = -1.9, 62.75, 18.4, 3.5
OPENING = (5.5, 56.3, 13.2, 3.5)             # y0, y1, half width, radius: the glass you can see
ACTIVE = (12.18, 54.90, 11.35)               # y0, y1, half width: the lit screen
BTN = (-0.2, 3.3, 6.2, 16.0)                 # y0, y1, |x| inner, |x| outer
MARK_Y, BOOT_X, KEY_X = 1.55, 8.75, -9.35
HOME_Y = 8.8                                 # home key ring, centred across the glass
K = 4.72                                     # px per mm: 1.25 x life size at 96 px per inch
OX, OY = 152, 24


def X(y): return OX + (y - OUT_Y0) * K
def Y(x): return OY + (OUT_X - x) * K


def chip(x, y, name, anchor="end"):
    w = 34
    x0 = x - w if anchor == "end" else x
    play = name == "PLAY"
    return (f'<rect x="{x0}" y="{y - 11}" width="{w}" height="14.5" fill="{RED if play else "#fff"}" stroke="{RED if play else INK}" stroke-width="1"/>'
            f'<text class="n" x="{x0 + w / 2}" y="{y}" text-anchor="middle" style="fill:{"#fff" if play else INK}">{name}</text>')


def device_svg(play_upper, screen_img):
    up, lo = ("PLAY", "BACK") if play_upper else ("BACK", "PLAY")
    o = []
    a = o.append
    a('<svg viewBox="0 0 470 223" xmlns="http://www.w3.org/2000/svg" role="img" aria-label="The reader, front view">')
    # body
    a(f'<rect x="{X(OUT_Y0):.1f}" y="{Y(OUT_X):.1f}" width="{(OUT_Y1 - OUT_Y0) * K:.1f}" height="{2 * OUT_X * K:.1f}" rx="{CORNER_R * K:.1f}" fill="{G2}" stroke="{INK}" stroke-width="1.6"/>')
    # glass and screen
    y0, y1, hx, r = OPENING
    a(f'<rect x="{X(y0):.1f}" y="{Y(hx):.1f}" width="{(y1 - y0) * K:.1f}" height="{2 * hx * K:.1f}" rx="{r * K:.1f}" fill="#0e0d0c"/>')
    y0, y1, hx = ACTIVE
    a(f'<image href="{screen_img}" x="{X(y0):.1f}" y="{Y(hx):.1f}" width="{(y1 - y0) * K:.1f}" height="{2 * hx * K:.1f}" preserveAspectRatio="none"/>')
    # home key
    hxp, hyp = X(HOME_Y), Y(0)
    a(f'<circle cx="{hxp:.1f}" cy="{hyp:.1f}" r="6.8" fill="none" stroke="{AMBER}" stroke-width="1.8"/>')
    # buttons: upper is BOOT (ring), lower is KEY (dot)
    by0, by1, bi, bo = BTN
    for upper in (True, False):
        name = up if upper else lo
        play = name == "PLAY"
        ytop = Y(bo) if upper else Y(-bi)
        a(f'<rect x="{X(by0):.1f}" y="{ytop:.1f}" width="{(by1 - by0) * K:.1f}" height="{(bo - bi) * K:.1f}" fill="{RED if play else "#fff"}" stroke="{INK}" stroke-width="1.2"/>')
        mc = "#fff" if play else INK
        if upper:
            a(f'<circle cx="{X(MARK_Y):.1f}" cy="{Y(BOOT_X):.1f}" r="4.6" fill="none" stroke="{mc}" stroke-width="1.5"/>')
        else:
            a(f'<circle cx="{X(MARK_Y):.1f}" cy="{Y(KEY_X):.1f}" r="3.8" fill="{mc}"/>')
    # USB plug stub on the left end
    uy = Y(-0.15)
    a(f'<rect x="{X(OUT_Y0) - 15:.1f}" y="{uy - 14:.1f}" width="14" height="28" rx="3" fill="#fff" stroke="{INK}" stroke-width="1.2" stroke-dasharray="3 2.2"/>')
    # callouts, left side: text ends at lx
    lx = 118
    cy_up, cy_lo = Y((bi + bo) / 2), Y(-(bi + bo) / 2)
    a(f'<path class="lead" d="M{lx + 5} {cy_up:.1f} H{X(by0) - 2:.1f}"/><circle cx="{X(by0) - 2:.1f}" cy="{cy_up:.1f}" r="1.9" fill="{INK}"/>')
    a(chip(lx, cy_up - 9, up))
    a(f'<text x="{lx}" y="{cy_up + 7:.1f}" text-anchor="end">upper button,</text>')
    a(f'<text x="{lx}" y="{cy_up + 20:.1f}" text-anchor="end">marked with a ring</text>')
    a(f'<path class="lead" d="M{lx + 5} {uy:.1f} H{X(OUT_Y0) - 16:.1f}"/>')
    a(f'<text class="n" x="{lx}" y="{uy - 1:.1f}" text-anchor="end">USB-C</text>')
    a(f'<text x="{lx}" y="{uy + 12:.1f}" text-anchor="end">charging port</text>')
    a(f'<path class="lead" d="M{lx + 5} {cy_lo:.1f} H{X(by0) - 2:.1f}"/><circle cx="{X(by0) - 2:.1f}" cy="{cy_lo:.1f}" r="1.9" fill="{INK}"/>')
    a(chip(lx, cy_lo - 9, lo))
    a(f'<text x="{lx}" y="{cy_lo + 7:.1f}" text-anchor="end">lower button,</text>')
    a(f'<text x="{lx}" y="{cy_lo + 20:.1f}" text-anchor="end">marked with a dot.</text>')
    a(f'<text x="{lx}" y="{cy_lo + 33:.1f}" text-anchor="end" style="font-weight:700">It wakes the reader.</text>')
    # home key: leader down and out below the body
    bottom = Y(-OUT_X)
    a(f'<path class="lead" d="M{hxp:.1f} {hyp + 9.5:.1f} V{bottom + 15:.1f} H{hxp + 10:.1f}"/>')
    a(f'<text class="n" x="{hxp + 15:.1f}" y="{bottom + 18.5:.1f}">HOME KEY</text>')
    a(f'<text x="{hxp + 72:.1f}" y="{bottom + 18.5:.1f}">tap it to go back, or for the menu</text>')
    # screen: label above
    top = Y(OUT_X)
    sx = X(ACTIVE[1]) - 40
    a(f'<path class="lead" d="M{sx:.1f} {Y(ACTIVE[2]) + 6:.1f} V{top - 12:.1f} H{sx - 8:.1f}"/><circle cx="{sx:.1f}" cy="{Y(ACTIVE[2]) + 6:.1f}" r="1.9" fill="#fff"/>')
    a(f'<text x="{sx - 13:.1f}" y="{top - 8.5:.1f}" text-anchor="end">swipe, tap, or touch and hold</text>')
    a(f'<text class="n" x="{sx - 190:.1f}" y="{top - 8.5:.1f}" text-anchor="end">TOUCH SCREEN</text>')
    a('</svg>')
    return "".join(o)


ICON_BOLT = (f'<svg class="ico" width="25" height="13" viewBox="0 -1 25 13"><rect x="0.6" y="0.6" width="21" height="9.8" fill="none" stroke="{INK}" stroke-width="1.2"/>'
             f'<rect x="22" y="3.2" width="2.2" height="4.6" fill="{INK}"/>'
             f'<path d="M13.5 -1 L6.5 6.2 H10.6 L8.5 12 L15.5 4.8 H11.4 Z" fill="{GREEN}" stroke="#fff" stroke-width="1.6" paint-order="stroke"/></svg>')


def data_uri(path, mime):
    with open(path, "rb") as f:
        return f"data:{mime};base64," + base64.b64encode(f.read()).decode()


def wifi_shot(src, dst):
    """The Wi-Fi screen with its code redrawn as a pattern that looks like a code
    but cannot be scanned: the simulator's code holds the simulator's password,
    and a printed one would send people to a network that refuses them."""
    im = Image.open(src).convert("RGB")
    s = im.size[0] // 320                      # screenshot scale
    x0, y0, side = 2 * s, 2 * s, 165 * s
    px = im.load()
    for y in range(y0, y0 + side):
        for x in range(x0, x0 + side):
            px[x, y] = (255, 255, 255)
    n, rnd = 29, random.Random(7)
    m = (side - 16 * s) / n
    g0 = x0 + 8 * s
    def cell(i, j, c=(0, 0, 0)):
        for y in range(int(g0 + j * m), int(g0 + (j + 1) * m)):
            for x in range(int(g0 + i * m), int(g0 + (i + 1) * m)):
                px[x, y] = c
    corners = [(0, 0), (n - 7, 0), (0, n - 7)]
    for j in range(n):
        for i in range(n):
            in_corner = any(ci - 1 <= i <= ci + 7 and cj - 1 <= j <= cj + 7 for ci, cj in corners)
            if not in_corner and rnd.random() < 0.47:
                cell(i, j)
    for ci, cj in corners:                     # hollow squares: no solid centre, so not a finder pattern
        for t in range(7):
            cell(ci + t, cj); cell(ci + t, cj + 6); cell(ci, cj + t); cell(ci + 6, cj + t)
    im.save(dst, optimize=True)


def font_faces(literata_dir):
    faces = []
    def add(family, weight, style, path, fmt):
        if path and os.path.exists(path):
            faces.append(f'@font-face {{ font-family: "{family}"; font-weight: {weight}; font-style: {style}; '
                         f'src: url({data_uri(path, "font/" + fmt)}) format("{ {"otf": "opentype", "ttf": "truetype"}.get(fmt, fmt) }"); }}')
        else:
            print(f"  font not found, falling back: {family} {weight} {style}", file=sys.stderr)
    add("Inter Display", 900, "normal", "/usr/share/fonts/opentype/inter/InterDisplay-Black.otf", "otf")
    add("JetBrains Mono", 700, "normal", "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Bold.ttf", "ttf")
    add("JetBrains Mono", 400, "normal", "/usr/share/fonts/truetype/jetbrains-mono/JetBrainsMono-Regular.ttf", "ttf")
    for w, st in ((400, "normal"), (400, "italic"), (700, "normal")):
        add("Literata", w, st, os.path.join(literata_dir, f"literata-latin-{w}-{st}.woff2") if literata_dir else None, "woff2")
    return "\n".join(faces)


RENDER_JS = """
const { chromium } = require('playwright');
(async () => {
  const [html, pdf] = process.argv.slice(1);
  const b = await chromium.launch();
  const p = await b.newPage();
  await p.goto('file://' + html);
  await p.evaluate(() => document.fonts.ready);
  const over = await p.evaluate(() => { const e = document.querySelector('.page'); return e.scrollHeight - e.clientHeight; });
  await p.pdf({ path: pdf, preferCSSPageSize: true, printBackground: true });
  await b.close();
  console.log('overflow px: ' + over);
})();
"""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--shots", default=os.path.join(ROOT, "sim", "out"))
    ap.add_argument("--literata", default=os.environ.get("LITERATA_DIR", ""))
    ap.add_argument("--out", default=HERE)
    a = ap.parse_args()

    img = os.path.join(HERE, "img")
    os.makedirs(img, exist_ok=True)
    for name in ("12_playing", "08_paused", "63_page_next"):
        Image.open(os.path.join(a.shots, name + ".png")).convert("RGB").save(os.path.join(img, name + ".png"), optimize=True)
    wifi_shot(os.path.join(a.shots, "30_wifi_hotspot.png"), os.path.join(img, "wifi_upload.png"))

    fw = re.search(r'FW_VERSION "([^"]+)"', open(os.path.join(ROOT, "src", "config.h")).read()).group(1)
    tpl = open(os.path.join(HERE, "guide.template.html")).read()
    faces = font_faces(a.literata)
    png = lambda n: data_uri(os.path.join(img, n), "image/png")
    play_chip = '<span class="k play">PLAY</span>'
    back_chip = '<span class="k">BACK</span>'
    variants = {
        # file suffix: (PLAY is the upper button, wake sentence, wake button, footer note)
        "play-lower": (False, f"a press of {play_chip}. The other button cannot wake it.", play_chip, "SET UP WITH SWAP BUTTONS OFF"),
        "play-upper": (True, f"a press of {back_chip}, the lower button. {play_chip} cannot wake it.", back_chip, "SET UP WITH SWAP BUTTONS ON"),
    }
    for suffix, (play_upper, wake, wake_short, note) in variants.items():
        html = tpl
        for k, v in {
            "FONT_FACES": faces, "DEVICE_SVG": device_svg(play_upper, png("12_playing.png")),
            "IMG_PAUSED": png("08_paused.png"), "IMG_PAGE": png("63_page_next.png"), "IMG_WIFI": png("wifi_upload.png"),
            "ICON_BOLT": ICON_BOLT, "WAKE_TEXT": wake, "WAKE_SHORT": wake_short,
            "FW": f"{fw} &middot; {note}", "FOOT_RIGHT": "github.com/EddyOut/RSVP-Reader",
        }.items():
            html = html.replace("{{" + k + "}}", v)
        assert "{{" not in html, re.findall(r"\{\{\w+\}\}", html)
        os.makedirs(os.path.join(a.out, "build"), exist_ok=True)   # the filled-in HTML, fonts and images inlined
        hp = os.path.join(a.out, "build", f"rsvp-reader-quick-guide-{suffix}.html")
        open(hp, "w").write(html)
        pdf = os.path.join(a.out, f"rsvp-reader-quick-guide-{suffix}.pdf")
        r = subprocess.run(["node", "-e", RENDER_JS, hp, pdf], capture_output=True, text=True)
        print(suffix, r.stdout.strip(), r.stderr.strip())
        if r.returncode or "overflow px: 0" not in r.stdout:
            sys.exit("the page did not render, or its content no longer fits one page")


if __name__ == "__main__":
    main()
