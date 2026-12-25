// RSVP Reader for the LilyGO T-Display-S3 (touch).
// One word at a time, red focus letter at a fixed position, books from EPUB via Wi-Fi.
#include <Arduino.h>
#include <esp_sleep.h>
#include <esp_idf_version.h>
#include <driver/rtc_io.h>
#include <algorithm>
#include "lgfx_tdisplay.h"
#include "app.h"
#include "paginate.h"
#include "build_info.h"

using lgfx::textdatum_t;

LGFX tft;
static LGFX_Sprite canvas(&tft);
Settings settings;
Book book;

// ---------------------------------------------------------------------------
// Look
// ---------------------------------------------------------------------------
static constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
static constexpr uint16_t C_BG = 0x0000;
static constexpr uint16_t C_FG = 0xFFFF;
static constexpr uint16_t C_RED = rgb(255, 55, 45);
static constexpr uint16_t C_DIM = rgb(150, 150, 150);   // secondary text
static constexpr uint16_t C_LIGHT = rgb(200, 200, 200);
static constexpr uint16_t C_DARK = rgb(40, 40, 40);
static constexpr uint16_t C_ACC = rgb(255, 170, 40);
static constexpr uint16_t C_SEL = rgb(28, 56, 104);
static constexpr uint16_t C_PRESS = rgb(56, 104, 184);  // a control while a finger is on it
static constexpr uint16_t C_GREEN = rgb(80, 200, 90);
static constexpr uint16_t C_BTN = rgb(55, 55, 55);

static const uint16_t SLEEP_MIN[] = {1, 2, 5, 10, 30, 0};  // 0 = never
static const uint8_t BRIGHT[] = {40, 90, 160, 255};
static const char* SIZE_NAMES[] = {"Small", "Medium", "Large"};
// The word-size setting picks one of the last three; the first two are only
// fallbacks for words too long to fit at the chosen size.
static const lgfx::IFont* WORD_FONTS[] = {&fonts::DejaVu18, &fonts::DejaVu24, &fonts::DejaVu40, &fonts::DejaVu56, &fonts::DejaVu72};
static const int WORD_FONT_BASE = 2;
// Interface text. The reading word keeps DejaVu, whose wide spacing suits one
// word at a time; for menus it wastes width.
static const lgfx::IFont* F_SMALL = &fonts::FreeSans9pt7b;       // secondary text, about 2.3 mm tall
static const lgfx::IFont* F_TEXT = &fonts::FreeSans12pt7b;
static const lgfx::IFont* F_TITLE = &fonts::FreeSansBold9pt7b;
static const lgfx::IFont* F_BIG = &fonts::FreeSans18pt7b;
// Page mode text, by the "Page text" setting. Seven lines of the large size or
// eight of the small fill the screen above the progress bar.
struct PageStyle { const lgfx::IFont* font; uint8_t lh, lines, indent; };
static constexpr PageStyle PAGE_STYLES[] = {{&fonts::FreeSans9pt7b, 20, 8, 12}, {&fonts::FreeSans12pt7b, 23, 7, 14}};
static_assert(PAGE_STYLES[0].lines <= PG_MAX_LINES && PAGE_STYLES[1].lines <= PG_MAX_LINES, "a page has more lines than pgLayout is given room for");
static const char* PAGE_SIZE_NAMES[] = {"Small", "Large"};
static const int PAGE_MX = 6, PAGE_TOP = 3;     // side margin, top of the first line
static const int PAGE_HEAD_WORDS = 12;          // a chapter's first paragraph can be its heading if it is no longer than this
static const int PROG_H = 3;
static const int HEADER_H = 26;
static const int ROW_H = 48;                    // about 6.4 mm: a fingertip can hit one row
static const int INFO_ROW_H = 20;               // About: read-only lines, all on one screen
static const int LIST_AREA_H = SCREEN_H - HEADER_H;  // 144 px = 3 rows
static const int BACK_W = 96;                   // touch width of the "< Back" button
static const int BAR_H = 36;                    // touch height of the paused screen's buttons

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
enum EvType : uint8_t {
  EV_A_SHORT = 1, EV_A_LONG, EV_B_SHORT, EV_B_LONG,
  EV_T_DOWN, EV_T_DRAG, EV_TAP, EV_HOLD, EV_T_CANCEL,
  EV_SW_UP, EV_SW_DOWN, EV_SW_LEFT, EV_SW_RIGHT, EV_HOME
};
struct Event { EvType t; int16_t x, y, dx, dy; };
static Event evq[16];
static uint8_t evHead = 0, evTail = 0;
static void pushEv(EvType t, int16_t x = 0, int16_t y = 0, int16_t dx = 0, int16_t dy = 0) {
  uint8_t n = (evHead + 1) & 15;
  if (n == evTail) return;
  evq[evHead] = {t, x, y, dx, dy};
  evHead = n;
}
static bool popEv(Event& e) {
  if (evHead == evTail) return false;
  e = evq[evTail];
  evTail = (evTail + 1) & 15;
  return true;
}

// Buttons: btns[0] = KEY (GPIO14), btns[1] = BOOT (GPIO0).
// Logical A = play/pause, B = rewind. A is KEY unless "Swap buttons" is on.
struct Btn { uint8_t pin; bool down; bool raw; uint32_t tChange; uint32_t t0; bool longDone; };
static Btn btns[2] = {{PIN_BUTTON_2, false, false, 0, 0, false}, {PIN_BUTTON_1, false, false, 0, 0, false}};

static void initButtons() {
  for (auto& b : btns) {
    pinMode(b.pin, INPUT_PULLUP);
    bool r = digitalRead(b.pin) == LOW;
    b.raw = r;
    b.down = r;        // a button held at boot (e.g. the wake press) is ignored until released
    b.longDone = r;
    b.tChange = millis();
  }
}

static void pollButtons() {
  uint32_t now = millis();
  for (int i = 0; i < 2; i++) {
    Btn& b = btns[i];
    bool r = digitalRead(b.pin) == LOW;
    if (r != b.raw) { b.raw = r; b.tChange = now; }
    if (now - b.tChange < 25) continue;
    bool isA = (i == 0) != settings.swapButtons;
    if (r && !b.down) { b.down = true; b.t0 = now; b.longDone = false; }
    else if (r && b.down && !b.longDone && now - b.t0 >= LONG_PRESS_MS) { b.longDone = true; pushEv(isA ? EV_A_LONG : EV_B_LONG); }
    else if (!r && b.down) { b.down = false; if (!b.longDone) pushEv(isA ? EV_A_SHORT : EV_B_SHORT); }
  }
}

// Touch. The driver validates each report, the recogniser (gesture.cpp) turns
// the samples into gestures, and this maps them onto UI events.
static bool touchOK = false;
static GestureRecognizer gest;
static uint32_t tPoll = 0;

static void mapTouch(int16_t rx, int16_t ry, int16_t& sx, int16_t& sy) {
  int16_t x = TOUCH_SWAP_XY ? ry : rx;
  int16_t y = TOUCH_SWAP_XY ? rx : ry;
  if (TOUCH_INVERT_X) x = SCREEN_W - 1 - x;
  if (TOUCH_INVERT_Y) y = SCREEN_H - 1 - y;
  if (settings.flip) { x = SCREEN_W - 1 - x; y = SCREEN_H - 1 - y; }
  sx = constrain(x, 0, SCREEN_W - 1);
  sy = constrain(y, 0, SCREEN_H - 1);
}

static void pollTouch() {
  if (!touchOK) return;
  uint32_t now = millis();
  if (now - tPoll < TOUCH_POLL_MS) return;
  tPoll = now;
  int16_t rx = 0, ry = 0, sx = 0, sy = 0;
  TouchKind kind = touchRead(rx, ry);
  if (kind == TOUCH_POINT) mapTouch(rx, ry, sx, sy);
#if TOUCH_TRACE
  if (kind != TOUCH_NONE) Serial.printf("touch %lu %s raw %d,%d screen %d,%d\n", (unsigned long)now, kind == TOUCH_HOME ? "home" : "point", rx, ry, sx, sy);
#endif
  static const EvType MAP[] = {EV_T_CANCEL, EV_T_DOWN, EV_T_DRAG, EV_TAP, EV_HOLD, EV_T_CANCEL, EV_SW_UP, EV_SW_DOWN, EV_SW_LEFT, EV_SW_RIGHT, EV_HOME};
  Gesture g;
  if (!gest.feed(now, kind, sx, sy, g)) return;
#if TOUCH_TRACE
  Serial.printf("gesture %d at %d,%d d %d,%d\n", (int)g.type, g.x, g.y, g.dx, g.dy);
#endif
  pushEv(MAP[g.type], g.x, g.y, g.dx, g.dy);
}

// ---------------------------------------------------------------------------
// Battery
// ---------------------------------------------------------------------------
static uint32_t batMv = 0, batT = 0;
static uint8_t batLowReads = 0;
// The board has no charge-status line to the processor. All it can see is the
// battery pin, which follows the USB rail (well above a full cell) whenever a
// cable is in. So "on USB" is known; whether the cell is still charging or
// already full, and its level, are not, until the cable comes out.
static bool usbPower = false;
static void readBattery(bool force = false) {
  if (!force && millis() - batT < BAT_READ_MS) return;
  batT = millis();
  uint32_t s = 0;
  for (int i = 0; i < 8; i++) s += analogReadMilliVolts(PIN_BAT_VOLT);
  batMv = s / 8 * 2;  // 1/2 divider
  if (batMv > BAT_USB_MV) usbPower = true;
  else if (batMv < BAT_USB_MV - BAT_USB_HYST_MV) usbPower = false;  // a sagging supply near the threshold doesn't flap
  if (batMv > BAT_PRESENT_MV && batMv < BAT_CUTOFF_MV) { if (batLowReads < 255) batLowReads++; }
  else batLowReads = 0;
}
static int batteryPct() {
  static const uint16_t mv[] = {3300, 3600, 3700, 3800, 3900, 4000, 4100, 4200};
  static const uint8_t pc[] = {0, 10, 30, 50, 65, 80, 92, 100};
  if (batMv <= mv[0]) return 0;
  for (int i = 1; i < 8; i++)
    if (batMv <= mv[i]) return pc[i - 1] + (int)(batMv - mv[i - 1]) * (pc[i] - pc[i - 1]) / (mv[i] - mv[i - 1]);
  return 100;
}
// What the battery icon shows: -1 on USB, else its fill width and colour. The
// screen is redrawn when this changes, not on every millivolt of ADC noise.
static int batteryLook() {
  if (usbPower) return -1;
  int p = batteryPct();
  return (18 * p / 100) | (p <= 20 ? 0x100 : 0);
}
static void boltAt(int cx, int y, uint16_t c) {  // 9 x 13, top at y
  canvas.fillTriangle(cx + 3, y, cx - 4, y + 7, cx + 1, y + 7, c);
  canvas.fillTriangle(cx - 3, y + 12, cx + 4, y + 5, cx - 1, y + 5, c);
}
static void drawBattery(int xr, int y, uint16_t bg = C_BG) {  // xr = right edge
  int x = xr - 24;
  canvas.drawRect(x, y, 22, 11, C_DIM);
  canvas.fillRect(x + 22, y + 3, 2, 5, C_DIM);
  int look = batteryLook();
  if (look < 0) {  // on USB: a bolt through the cell, and no level (it can't be read)
    for (int dx = -1; dx <= 1; dx++)
      for (int dy = -1; dy <= 1; dy++)
        if (dx || dy) boltAt(x + 11 + dx, y - 1 + dy, bg);  // gap around the bolt
    boltAt(x + 11, y - 1, C_GREEN);
    return;
  }
  canvas.fillRect(x + 2, y + 2, look & 0xFF, 7, look & 0x100 ? C_RED : C_GREEN);
}

// ---------------------------------------------------------------------------
// UI state
// ---------------------------------------------------------------------------
enum Screen { SCR_READER, SCR_LIST, SCR_WIFI };
enum ListKind { L_MAIN, L_LIBRARY, L_CHAPTERS, L_BOOKMARKS, L_SETTINGS, L_DEVICE, L_ABOUT, L_STATS };
enum RowStyle : uint8_t { ROW_PLAIN, ROW_STEPPER, ROW_CHEVRON, ROW_DELETE };
struct Row { String l, r, sub; uint16_t lc, rc; int id; RowStyle style; };  // id 0 = read-only: no highlight, no action

static Screen screen = SCR_READER;
static ListKind listKind = L_MAIN;
static std::vector<Row> rows;
static int sel = 0, scrollPx = 0, pendingConfirm = -1;
static std::vector<BookInfo> lib;
static bool libValid = false;  // the library is rescanned only after it can have changed
static String listTitle;

// What the finger is resting on, so it can be drawn pressed before it fires.
static int pressRow = -1;      // list row
static bool pressBack = false; // "< Back" in a list header
static int pressBtn = 0;       // paused screen: 1 = Menu, 2 = + Bookmark, 3 = Page

static bool playing = false;
static uint32_t nextAt = 0, playT0 = 0, lastSave = 0, lastInput = 0;
static int ramp = 0;
static bool dirty = true;
static String toastMsg;
static uint32_t toastUntil = 0, wpmUntil = 0;
static uint32_t sessionWords = 0;
static String wifiReopen;
static uint32_t lastWebEv = 0;
static uint32_t wordDrawUs = 0;  // time to draw and send the last word shown while playing

// Page mode (book.page): the paused book as ordinary pages. The place is still
// book.pos; the page shown is the one that holds it.
static std::vector<uint32_t> pgStarts;  // first word of each page of the section [pgA, pgB)
static uint32_t pgA = 0, pgB = 0, pgGen = 0;
static uint32_t pgHeadEnd = 0;          // words pgA..pgHeadEnd-1 are a chapter heading
static int pgSize = -1;                 // text size the cache was laid out for
static PageFont pgFont;
static bool pgMark = true;              // the place was reached some other way than a page turn: mark the word
static uint32_t pgInfoUntil = 0;        // chapter and page number are showing over the text

// Where the buttons are as the reader is held, for the on-screen hints. With
// the default rotation the buttons and the USB port are on the left, and KEY
// (GPIO14) is the lower of the two. "Flip screen" is for holding the reader
// the other way round, which puts KEY on top. "Swap buttons" moves play/pause
// to the other button; only KEY can wake the reader either way.
static bool keyIsTop() { return settings.flip; }
static bool playIsTop() { return settings.flip != settings.swapButtons; }

static void toast(const String& m, uint32_t ms = 1400) { toastMsg = m; toastUntil = millis() + ms; dirty = true; }

static void clearPress() {
  if (pressRow >= 0 || pressBack || pressBtn) dirty = true;
  pressRow = -1;
  pressBack = false;
  pressBtn = 0;
}

// Called on every screen change: the touch that caused it, and any that lands
// in the next moment, must not act on the screen that just appeared.
static void touchLock() {
  gest.suppress(millis(), INPUT_LOCK_MS);
  clearPress();
}

String fwVersionFull() {
  String s = FW_VERSION " build " + String(FW_BUILD_NUM) + " (" FW_GIT_SHA;
  if (FW_GIT_DIRTY) s += ", modified";
  return s + ")";
}

static String fmtDuration(uint32_t minutes) {
  char b[24];
  if (minutes >= 60) snprintf(b, sizeof b, "%luh %02lum", (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
  else snprintf(b, sizeof b, "%lum", (unsigned long)minutes);
  return String(b);
}
static String fmtMB(size_t bytes) {
  char b[16];
  snprintf(b, sizeof b, "%.1f", bytes / 1048576.0);
  return String(b);
}
static int pctOf(uint32_t pos, uint32_t total) { return total ? (int)((uint64_t)pos * 100 / total) : 0; }
static uint32_t minutesLeft() {
  if (!book.loaded) return 0;
  uint32_t rem = book.wordCount - book.pos;
  return (uint32_t)((float)rem / settings.wpm * 1.12f + 0.5f);  // ~12% for punctuation pauses
}

// Fit text into maxw pixels with the current font, adding ".." if cut.
static String fitText(const String& s, int maxw) {
  if (canvas.textWidth(s.c_str()) <= maxw) return s;
  String t = s;
  while (t.length() > 1 && canvas.textWidth((t + "..").c_str()) > maxw) t.remove(t.length() - 1);
  return t + "..";
}

static void applyDisplaySettings() {
  tft.setRotation(settings.flip ? ROTATION_FLIPPED : ROTATION_DEFAULT);
  tft.setBrightness(BRIGHT[settings.brightIdx]);
}

// ---------------------------------------------------------------------------
// Reader logic
// ---------------------------------------------------------------------------
static uint32_t wordDelay(uint32_t i) {
  char w[64];
  int n = (int)wordText(i, w, sizeof w);
  float m = 1.0f;
  int letters = 0;
  for (int k = 0; k < n; k++) if (isalnum((uint8_t)w[k])) letters++;
  if (letters > 6) m += min(0.08f * (letters - 6), 0.9f);
  int k = n - 1;
  while (k >= 0 && strchr("\"')]*", w[k])) k--;
  char c = k >= 0 ? w[k] : 0;
  if (wordParaEnd(i)) m += 1.8f;
  else if (c == '.' || c == '!' || c == '?') m += 1.3f;
  else if (c == ',' || c == ';' || c == ':' || c == '-') m += 0.6f;
  if (ramp > 0) { m *= 1.0f + 0.15f * ramp; ramp--; }
  return (uint32_t)(60000.0f / settings.wpm * m);
}

static void startPlay() {
  if (!book.loaded) return;
  if (book.pos + 1 >= book.wordCount) { toast("End of book"); return; }
  playing = true;
  clearPress();
  ramp = RAMP_WORDS;
  playT0 = millis();
  lastSave = millis();
  nextAt = millis() + wordDelay(book.pos);
  dirty = true;
}

static void stopPlay() {
  if (!playing) return;
  playing = false;
  pgMark = true;  // in Page mode, show the word reading stopped on
  settings.statMs += millis() - playT0;
  saveBookState();
  saveStats();
  dirty = true;
}

static void jumpTo(uint32_t w) {
  if (!book.loaded) return;
  book.pos = min(w, book.wordCount - 1);
  pgMark = true;
  ramp = RAMP_WORDS;
  if (playing) nextAt = millis() + wordDelay(book.pos);
  dirty = true;
}

// A jump from a menu (chapter, bookmark). Remembers where you were so a wrong
// pick can be undone with "Back to previous spot".
static void jumpFromMenu(uint32_t w) {
  if (!book.loaded) return;
  uint32_t from = book.pos;
  jumpTo(w);
  uint32_t d = from > book.pos ? from - book.pos : book.pos - from;
  if (d > UNDO_MIN_WORDS) book.prev = from;
  saveBookState();
}

static void rewindSentence() {
  if (!book.loaded) return;
  uint32_t s = sentenceStart(book.pos);
  if (book.pos - s < 2 && s > 0) s = sentenceStart(s - 1);
  jumpTo(s);
}

static void forwardSentence() {
  if (!book.loaded) return;
  uint32_t e = sentenceEnd(book.pos);
  if (e + 1 < book.wordCount) jumpTo(e + 1);
}

static void changeWpm(int d) {
  int w = constrain((int)settings.wpm + d, WPM_MIN, WPM_MAX);
  settings.wpm = w;
  wpmUntil = millis() + 1200;
  dirty = true;
}

static void addBookmark() {
  if (!book.loaded) return;
  uint32_t p = book.pos;
  if (std::find(book.bookmarks.begin(), book.bookmarks.end(), p) != book.bookmarks.end()) { toast("Already bookmarked"); return; }
  if (book.bookmarks.size() >= MAX_BOOKMARKS) { toast("Bookmark list is full"); return; }
  book.bookmarks.push_back(p);
  std::sort(book.bookmarks.begin(), book.bookmarks.end());
  saveBookState();
  char b[40];
  snprintf(b, sizeof b, "Bookmark saved (%d%%)", pctOf(p, book.wordCount));
  toast(b);
}

// ---------------------------------------------------------------------------
// Page mode
// ---------------------------------------------------------------------------
static PageText pageText() { return {book.text, book.words, book.wordCount}; }
static PageGeom pageGeom() {
  const PageStyle& st = PAGE_STYLES[settings.pageSize];
  return {(uint16_t)(SCREEN_W - 2 * PAGE_MX), st.lines, st.indent};
}

// Makes pgStarts describe the section that holds the place. Cheap when it
// already does; otherwise it lays the section out (at most a few tens of
// thousands of words, measured from a table of character widths).
static void ensurePages() {
  if (pgSize != settings.pageSize) {
    const lgfx::IFont* f = PAGE_STYLES[settings.pageSize].font;
    lgfx::FontMetrics m;
    for (int c = 0; c < 96; c++) {
      f->updateFontMetric(&m, 0x20 + c);
      pgFont.adv[c] = (uint8_t)constrain((int)m.x_advance, 0, 255);
    }
    pgStarts.clear();
  }
  bool same = !pgStarts.empty() && pgGen == book.gen && pgSize == settings.pageSize && book.pos >= pgA && book.pos < pgB;
  if (same) return;
  // The chapter holding the place: from its start to the next chapter's.
  int ci = chapterAt(book.pos);
  uint32_t cs = ci >= 0 ? book.chapters[ci].word : 0, ce = book.wordCount;
  for (const Chapter& c : book.chapters) if (c.word > book.pos) { ce = c.word; break; }
  pgSection(pageText(), cs, ce, book.pos, pgA, pgB);
  pgPaginate(pageText(), pgFont, pageGeom(), pgA, pgB, pgStarts);
  pgGen = book.gen;
  pgSize = settings.pageSize;
  pgHeadEnd = pgA;
  if (ci >= 0 && pgA == cs) {  // does the chapter open with its heading?
    uint32_t e = pgA;
    while (e < pgB && e - pgA < PAGE_HEAD_WORDS && !wordParaEnd(e)) e++;
    if (e + 1 < pgB && wordParaEnd(e)) {
      String para;
      char w[PG_WORD_CHARS + 1];
      for (uint32_t i = pgA; i <= e; i++) { wordText(i, w, sizeof w); para += w; para += ' '; }
      if (pgIsHeading(para.c_str(), book.chapters[ci].title.c_str())) pgHeadEnd = e + 1;
    }
  }
}

static void pageTurn(int dir) {
  ensurePages();
  int k = pgPageOf(pgStarts, book.pos);
  if (dir > 0) {
    if (k + 1 < (int)pgStarts.size()) book.pos = pgStarts[k + 1];
    else if (pgB < book.wordCount) book.pos = pgB;  // first page of the next section
    else { toast("End of book"); return; }
  } else {
    if (k > 0) book.pos = pgStarts[k - 1];
    else if (pgA > 0) {  // last page of the section before
      book.pos = pgA - 1;
      ensurePages();
      book.pos = pgStarts.back();
    } else { toast("Start of book"); return; }
  }
  pgMark = false;
  pgInfoUntil = 0;
  dirty = true;
  // Pages turn every few seconds, so the place is written to flash no more
  // often than while the words are running. Sleep saves it too.
  if (millis() - lastSave > SAVE_EVERY_MS) { saveBookState(); lastSave = millis(); }
}

// Switch this book between Page mode and the one-word reader. byHand: chosen
// from the paused screen or the menu, not by pausing.
static void setPageView(bool on, bool byHand) {
  if (!book.loaded) return;
  if (book.page != on) { book.page = on; saveBookState(); }
  pgMark = true;
  pgInfoUntil = 0;
  if (on && byHand) toast(playIsTop() ? "Hold the top button to read" : "Hold the bottom button to read", 2500);
  dirty = true;
}

// ---------------------------------------------------------------------------
// Drawing: reader
// ---------------------------------------------------------------------------
static void drawProgressBar() {
  int y = SCREEN_H - PROG_H;
  canvas.fillRect(0, y, SCREEN_W, PROG_H, C_DARK);
  if (!book.loaded || book.wordCount == 0) return;
  int w = (int)((uint64_t)book.pos * SCREEN_W / book.wordCount);
  canvas.fillRect(0, y, w, PROG_H, C_ACC);
  for (size_t c = 1; c < book.chapters.size(); c++) {
    int x = (int)((uint64_t)book.chapters[c].word * SCREEN_W / book.wordCount);
    canvas.drawFastVLine(x, y, PROG_H, C_BG);
  }
}

// Controls are drawn as shapes. Font glyphs such as "<", ">", "-" and "X" are
// the wrong weight and size to read as buttons.
static void iconChevron(int cx, int cy, int h, bool left, uint16_t c) {
  int d = left ? h / 2 : -(h / 2);
  canvas.drawWideLine(cx + d, cy - h, cx - d, cy, 1.1f, c);
  canvas.drawWideLine(cx - d, cy, cx + d, cy + h, 1.1f, c);
}
static void iconMinus(int cx, int cy, int r, uint16_t c) { canvas.fillRect(cx - r, cy - 1, 2 * r + 1, 3, c); }
static void iconPlus(int cx, int cy, int r, uint16_t c) {
  iconMinus(cx, cy, r, c);
  canvas.fillRect(cx - 1, cy - r, 3, 2 * r + 1, c);
}
static void iconX(int cx, int cy, int r, uint16_t c) {
  canvas.drawWideLine(cx - r, cy - r, cx + r, cy + r, 1.1f, c);
  canvas.drawWideLine(cx - r, cy + r, cx + r, cy - r, 1.1f, c);
}
static void iconMenu(int cx, int cy, uint16_t c) {
  for (int i = -1; i <= 1; i++) canvas.fillRect(cx - 9, cy + i * 6 - 1, 19, 3, c);
}
static void iconBookmark(int cx, int cy, uint16_t c, uint16_t bg) {  // a ribbon with a notched end
  canvas.fillRect(cx - 5, cy - 8, 11, 17, c);
  canvas.fillTriangle(cx - 5, cy + 9, cx + 5, cy + 9, cx, cy + 3, bg);
}
static void iconPage(int cx, int cy, uint16_t c, uint16_t bg) {  // a sheet with lines of text
  canvas.fillRect(cx - 7, cy - 9, 15, 19, c);
  for (int i = 0; i < 4; i++) canvas.fillRect(cx - 4, cy - 6 + i * 4, i == 3 ? 6 : 9, 2, bg);
}

// Messages take over the top strip, so they never cover what is being read
// or the row about to be tapped.
static void drawToast() {
  if (!toastUntil) return;
  canvas.fillRect(0, 0, SCREEN_W, HEADER_H + 2, C_SEL);
  canvas.setFont(F_TEXT);
  if (canvas.textWidth(toastMsg.c_str()) > SCREEN_W - 12) canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(C_FG);
  canvas.drawString(fitText(toastMsg, SCREEN_W - 12).c_str(), SCREEN_W / 2, HEADER_H / 2 + 1);
}

static void drawWord(const char* w, int cy) {
  int len = strlen(w);
  if (len == 0) return;
  int ls = 0;
  while (ls < len && !isalnum((uint8_t)w[ls])) ls++;
  int le = len;
  while (le > ls && !isalnum((uint8_t)w[le - 1])) le--;
  int letters = le - ls;
  int orp;
  if (letters <= 0) orp = len / 2;
  else orp = ls + max(0, (int)ceilf(letters * 0.35f) - 1);  // focus letter ~35% in
  char pre[64], mid[2], suf[64];
  memcpy(pre, w, orp); pre[orp] = 0;
  mid[0] = w[orp]; mid[1] = 0;
  strncpy(suf, w + orp + 1, sizeof suf - 1); suf[sizeof suf - 1] = 0;

  // Largest font, from the chosen size down, that keeps the focus letter on
  // its mark with the whole word on screen.
  int fi = WORD_FONT_BASE + settings.fontSize, wp = 0, wo = 0, ws = 0, x0 = 0;
  for (; fi >= 0; fi--) {
    canvas.setFont(WORD_FONTS[fi]);
    wp = canvas.textWidth(pre); wo = canvas.textWidth(mid); ws = canvas.textWidth(suf);
    x0 = ORP_X - wp - wo / 2;
    if (x0 >= 2 && x0 + wp + wo + ws <= SCREEN_W - 2) break;
  }
  if (fi < 0) {  // too long even at the smallest font: give up the mark and show as much as fits
    canvas.setFont(WORD_FONTS[0]);
    int total = wp + wo + ws;
    x0 = total <= SCREEN_W - 4 ? constrain(x0, 2, SCREEN_W - 2 - total) : 2;
  }
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_FG);
  canvas.drawString(pre, x0, cy);
  canvas.setTextColor(C_RED);
  canvas.drawString(mid, x0 + wp, cy);
  canvas.setTextColor(C_FG);
  canvas.drawString(suf, x0 + wp + wo, cy);
}

static void drawPlaying() {
  const int cy = 88;
  canvas.setFont(WORD_FONTS[WORD_FONT_BASE + settings.fontSize]);
  int half = canvas.fontHeight() / 2 + 6;
  canvas.drawFastHLine(24, cy - half, SCREEN_W - 48, C_DARK);
  canvas.drawFastHLine(24, cy + half, SCREEN_W - 48, C_DARK);
  canvas.drawFastVLine(ORP_X, cy - half, 9, C_DIM);
  canvas.drawFastVLine(ORP_X, cy + half - 8, 9, C_DIM);
  char w[64];
  wordText(book.pos, w, sizeof w);
  drawWord(w, cy);

  char b[24];
  snprintf(b, sizeof b, "%u wpm", settings.wpm);
  canvas.setTextDatum(textdatum_t::top_left);
  // The speed shows when playback starts and when it changes, then gets out
  // of the way.
  if (millis() < wpmUntil) { canvas.setFont(F_BIG); canvas.setTextColor(C_ACC); canvas.drawString(b, 6, 4); }
  else if (millis() - playT0 < 3000) { canvas.setFont(F_SMALL); canvas.setTextColor(C_DIM); canvas.drawString(b, 6, 4); }
  drawBattery(SCREEN_W - 4, 4);
}

static void drawButton(int x, int y, int w, int h, const char* label, uint16_t bg) {
  canvas.fillRoundRect(x, y, w, h, 5, bg);
  if (!label) return;
  canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(C_FG);
  canvas.drawString(label, x + w / 2, y + h / 2);
}

// Surrounding sentence while paused, current word in red.
// Surrounding sentence while paused, current word in red, centred between
// `top` and `bottom`.
static void drawContext(int x0, int top, int x1, int bottom) {
  canvas.setFont(F_TEXT);
  const int lh = 23;
  int maxLines = max(1, (bottom - top) / lh);
  int space = canvas.textWidth(" ");
  uint32_t s = sentenceStart(book.pos), e = sentenceEnd(book.pos);
  if (book.pos - s > 30) s = book.pos - 30;
  if (e - book.pos > 40) e = book.pos + 40;
  const int MAXW = 72;
  int16_t xs[MAXW], ls[MAXW];
  int n = 0, x = x0, line = 0, curLine = 0;
  char w[64];
  for (uint32_t i = s; i <= e && n < MAXW; i++, n++) {
    wordText(i, w, sizeof w);
    int ww = canvas.textWidth(w);
    if (x > x0 && x + ww > x1) { line++; x = x0; }
    xs[n] = x; ls[n] = line;
    if (i == book.pos) curLine = line;
    x += ww + space;
  }
  int first = curLine < maxLines ? 0 : curLine - maxLines + 2;
  int shown = min(maxLines, line + 1 - first);
  int y0 = top + (bottom - top - shown * lh) / 2;
  canvas.setTextDatum(textdatum_t::top_left);
  for (int k = 0; k < n; k++) {
    int l = ls[k] - first;
    if (l < 0 || l >= maxLines) continue;
    uint32_t i = s + k;
    wordText(i, w, sizeof w);
    canvas.setTextColor(i == book.pos ? C_RED : (i < book.pos ? C_DIM : C_FG));
    canvas.drawString(w, xs[k], y0 + l * lh);
  }
}

// Paused-screen buttons. The drawn boxes are smaller than the touch areas.
static const int BM_X0 = SCREEN_W - 108, BM_X1 = SCREEN_W - 30;
static const int PG_BTN_X = 54;  // the Page button sits beside Menu
static int pausedBtnAt(int x, int y) {
  if (y >= BAR_H) return 0;
  if (x < PG_BTN_X - 3) return 1;
  if (x < PG_BTN_X + 56) return 3;
  if (x >= BM_X0 && x < BM_X1) return 2;
  return 0;
}

static void drawPaused() {
  uint16_t bg = pressBtn == 1 ? C_PRESS : C_BTN;
  drawButton(2, 2, 46, 24, nullptr, bg);
  iconMenu(25, 14, C_FG);
  bg = pressBtn == 3 ? C_PRESS : C_BTN;
  drawButton(PG_BTN_X, 2, 46, 24, nullptr, bg);  // read as pages
  iconPage(PG_BTN_X + 23, 14, C_FG, bg);
  const int bx = SCREEN_W - 84;  // add-bookmark button: "+" and a ribbon
  bg = pressBtn == 2 ? C_PRESS : C_BTN;
  drawButton(bx, 2, 50, 24, nullptr, bg);
  iconPlus(bx + 15, 14, 5, C_FG);
  iconBookmark(bx + 34, 14, C_FG, bg);
  drawBattery(SCREEN_W - 4, 8);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.setTextDatum(textdatum_t::middle_center);
  const int tx = PG_BTN_X + 52, tw = bx - 6 - tx;
  canvas.drawString(fitText(book.title, tw).c_str(), tx + tw / 2, 14);

  drawContext(8, 30, SCREEN_W - 8, 126);

  int ci = chapterAt(book.pos);
  char left[48], right[48];
  if (ci >= 0) snprintf(left, sizeof left, "Ch %d/%u   %d%%", ci + 1, (unsigned)book.chapters.size(), pctOf(book.pos, book.wordCount));
  else snprintf(left, sizeof left, "%d%%", pctOf(book.pos, book.wordCount));
  snprintf(right, sizeof right, "%s left   %u wpm", fmtDuration(minutesLeft()).c_str(), settings.wpm);
  canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::top_left);
  canvas.setTextColor(C_LIGHT);
  canvas.drawString(left, 8, 128);
  canvas.setTextDatum(textdatum_t::top_right);
  canvas.setTextColor(millis() < wpmUntil ? C_ACC : C_LIGHT);
  canvas.drawString(right, SCREEN_W - 8, 128);
  if (ci >= 0) {
    canvas.setTextDatum(textdatum_t::top_left);
    canvas.setTextColor(C_DIM);
    canvas.drawString(fitText(book.chapters[ci].title, SCREEN_W - 16).c_str(), 8, 147);
  }
}

// Page mode: the page that holds the place. Only the text and the progress
// bar, unless the details are asked for with a tap.
static void drawPage() {
  ensurePages();
  const PageStyle& st = PAGE_STYLES[settings.pageSize];
  int k = pgPageOf(pgStarts, book.pos);
  uint32_t first = pgStarts[k];
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  uint32_t next = pgLayout(pageText(), pgFont, pageGeom(), pgA, first, pgB, lines, &n);
  bool mark = pgMark && book.pos != first;  // no mark needed when the place is where the page starts
  canvas.setFont(st.font);
  canvas.setTextDatum(textdatum_t::top_left);
  const int space = pgFont.adv[0];
  char w[PG_WORD_CHARS + 1];
  for (int l = 0; l < n; l++) {
    int x = PAGE_MX + lines[l].x, y = PAGE_TOP + l * st.lh;
    for (uint32_t i = lines[l].first; i < lines[l].first + lines[l].n; i++) {
      wordText(i, w, sizeof w);
      canvas.setTextColor(mark && i == book.pos ? C_RED : (i < pgHeadEnd ? C_ACC : C_FG));
      canvas.drawString(w, x, y);
      x += pgWordWidth(pageText(), pgFont, i) + space;
    }
  }
  // A ribbon in the corner when this page holds a bookmark.
  auto bm = std::lower_bound(book.bookmarks.begin(), book.bookmarks.end(), first);
  if (bm != book.bookmarks.end() && *bm < next) {
    canvas.fillRect(SCREEN_W - 6, 0, 5, 14, C_ACC);
    canvas.fillTriangle(SCREEN_W - 6, 14, SCREEN_W - 2, 14, SCREEN_W - 4, 10, C_BG);
  }
  if (!pgInfoUntil) return;
  // Details, over the first and last lines: where this is, and the battery.
  int ci = chapterAt(book.pos);
  canvas.fillRect(0, 0, SCREEN_W, HEADER_H, C_BTN);
  canvas.fillRect(0, SCREEN_H - PROG_H - HEADER_H, SCREEN_W, HEADER_H, C_BTN);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_FG);
  canvas.setTextDatum(textdatum_t::middle_left);
  String title = ci >= 0 && book.chapters[ci].title.length() ? book.chapters[ci].title : book.title;
  canvas.drawString(fitText(title, SCREEN_W - 50).c_str(), 6, HEADER_H / 2);
  drawBattery(SCREEN_W - 4, 8, C_BTN);
  char b[40];
  int by = SCREEN_H - PROG_H - HEADER_H / 2;
  snprintf(b, sizeof b, "Page %d of %d", k + 1, (int)pgStarts.size());
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_FG);
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.drawString(b, 6, by);
  if (ci >= 0) snprintf(b, sizeof b, "Ch %d/%u   %d%%", ci + 1, (unsigned)book.chapters.size(), pctOf(book.pos, book.wordCount));
  else snprintf(b, sizeof b, "%d%%", pctOf(book.pos, book.wordCount));
  canvas.setTextDatum(textdatum_t::middle_right);
  canvas.drawString(b, SCREEN_W - 6, by);
}

static void drawNoBook() {
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setFont(F_BIG);
  canvas.setTextColor(C_FG);
  canvas.drawString("RSVP Reader", SCREEN_W / 2, 50);
  canvas.setFont(F_TEXT);
  canvas.setTextColor(C_FG);
  canvas.drawString("No book open", SCREEN_W / 2, 92);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.drawString("Tap or press a button for the menu", SCREEN_W / 2, 122);
}

static void renderReader() {
  canvas.fillScreen(C_BG);
  if (!book.loaded) drawNoBook();
  else if (playing) drawPlaying();
  else if (book.page) drawPage();
  else drawPaused();
  if (book.loaded) drawProgressBar();
  drawToast();
}

// ---------------------------------------------------------------------------
// Lists (menus)
// ---------------------------------------------------------------------------
enum { M_CONT = 1, M_PREV, M_LIB, M_CHAP, M_BM, M_WIFI, M_SET, M_STATS, M_SLEEP, M_VIEW };
enum { S_WPM = 1, S_SIZE, S_DEVICE, S_PAUSE, S_PGSIZE };
enum { D_BRIGHT = 1, D_SLEEP, D_FLIP, D_SWAP, D_WIFI, D_FORGET, D_ABOUT };
enum { T_RESET = 1 };

static void addRow(const String& l, const String& r = "", int id = 0, uint16_t lc = C_FG, uint16_t rc = C_DIM, const String& sub = "", RowStyle style = ROW_PLAIN) {
  rows.push_back({l, r, sub, lc, rc, id, style});
}

static String bookmarkSnippet(uint32_t p) {
  char w[64];
  String snip;
  for (uint32_t i = p; i < p + 8 && i < book.wordCount; i++) { wordText(i, w, sizeof w); snip += (snip.length() ? " " : "") + String(w); }
  return snip;
}
static String bookmarkWhere(uint32_t p) {
  int ci = chapterAt(p);
  String s = String(pctOf(p, book.wordCount)) + "%";
  if (ci >= 0) s += "   " + (book.chapters[ci].title.length() ? book.chapters[ci].title : "Chapter " + String(ci + 1));
  return s;
}

// The cached library holds each book's position as it was on disk when it was
// scanned. The open book's position lives in memory, so copy it across.
static void syncLibPos() {
  if (!book.loaded) return;
  for (auto& b : lib) if (b.id == book.id) b.pos = book.pos;
}

static int rowH() { return listKind == L_ABOUT ? INFO_ROW_H : ROW_H; }
static int maxScroll() { return max(0, (int)rows.size() * rowH() - LIST_AREA_H); }

static void buildList() {
  rows.clear();
  char b[48];
  syncLibPos();
  switch (listKind) {
    case L_MAIN:
      listTitle = "Menu";
      if (book.loaded) addRow("Continue reading", String(pctOf(book.pos, book.wordCount)) + "%", M_CONT, C_ACC, C_DIM, book.title);
      if (book.loaded && book.prev != NO_POS) addRow("Back to previous spot", String(pctOf(book.prev, book.wordCount)) + "%", M_PREV);
      if (book.loaded) addRow(book.page ? "Read word by word" : "Read as pages", "", M_VIEW);
      addRow("Library", String(lib.size()) + (lib.size() == 1 ? " book" : " books"), M_LIB);
      if (book.loaded) addRow("Chapters", String(book.chapters.size()), M_CHAP);
      if (book.loaded) addRow("Bookmarks", String(book.bookmarks.size()), M_BM);
      addRow("Wi-Fi upload", "add books", M_WIFI);
      addRow("Settings", "", M_SET, C_FG, C_DIM, "", ROW_CHEVRON);
      addRow("Stats", "", M_STATS, C_FG, C_DIM, "", ROW_CHEVRON);
      addRow(pendingConfirm == M_SLEEP ? "Choose again to sleep" : "Sleep now", "", M_SLEEP, pendingConfirm == M_SLEEP ? C_RED : C_FG);
      break;
    case L_LIBRARY:
      listTitle = "Library";
      if (lib.empty()) addRow("No books yet", "", 0, C_DIM, C_DIM, "Add one with Wi-Fi upload");
      for (size_t i = 0; i < lib.size(); i++)
        addRow(lib[i].title, String(pctOf(lib[i].pos, lib[i].words)) + "%", (int)i + 1, (book.loaded && lib[i].id == book.id) ? C_ACC : C_FG, C_DIM, lib[i].author);
      break;
    case L_CHAPTERS:
      listTitle = "Chapters";
      if (book.chapters.empty()) addRow("No chapter list in this book", "", 0, C_DIM);
      for (size_t i = 0; i < book.chapters.size(); i++) {
        String t = book.chapters[i].title.length() ? book.chapters[i].title : "Chapter " + String(i + 1);
        addRow(t, String(pctOf(book.chapters[i].word, book.wordCount)) + "%", (int)i + 1, (int)i == chapterAt(book.pos) ? C_ACC : C_FG);
      }
      break;
    case L_BOOKMARKS:
      listTitle = "Bookmarks";
      if (book.bookmarks.empty()) addRow("No bookmarks yet", "", 0, C_DIM, C_DIM, playIsTop() ? "Hold the top button while reading" : "Hold the bottom button while reading");
      for (size_t i = 0; i < book.bookmarks.size(); i++)
        addRow(bookmarkSnippet(book.bookmarks[i]), "", (int)i + 1, C_FG, C_RED, bookmarkWhere(book.bookmarks[i]), ROW_DELETE);
      break;
    case L_SETTINGS:
      listTitle = "Reader settings";
      addRow("Speed", String(settings.wpm) + " wpm", S_WPM, C_FG, C_DIM, "", ROW_STEPPER);
      addRow("Word size", SIZE_NAMES[settings.fontSize], S_SIZE);
      addRow("When paused", settings.pausePage ? "Page" : "Sentence", S_PAUSE);
      addRow("Page text", PAGE_SIZE_NAMES[settings.pageSize], S_PGSIZE);
      addRow("Device settings", "", S_DEVICE, C_FG, C_DIM, "Screen, sleep, buttons, Wi-Fi, about", ROW_CHEVRON);
      break;
    case L_DEVICE:
      listTitle = "Device settings";
      addRow("Brightness", String((settings.brightIdx + 1) * 25) + "%", D_BRIGHT);
      addRow("Auto-sleep", SLEEP_MIN[settings.sleepIdx] ? String(SLEEP_MIN[settings.sleepIdx]) + " min" : String("Never"), D_SLEEP);
      addRow("Flip screen", settings.flip ? "On" : "Off", D_FLIP);
      addRow("Swap buttons", settings.swapButtons ? "On" : "Off", D_SWAP);
      addRow("Wi-Fi network", settings.wifiSsid.length() ? settings.wifiSsid : String("hotspot only"), D_WIFI);
      if (settings.wifiSsid.length()) addRow(pendingConfirm == D_FORGET ? "Choose again to forget" : "Forget Wi-Fi", "", D_FORGET, pendingConfirm == D_FORGET ? C_RED : C_FG);
      addRow("About", "v" FW_VERSION, D_ABOUT, C_FG, C_DIM, "", ROW_CHEVRON);
      break;
    case L_ABOUT:  // read-only, drawn as compact lines that all fit on one screen
      listTitle = "About";
      snprintf(b, sizeof b, "%s  build %d", FW_VERSION, FW_BUILD_NUM);
      addRow("Firmware", b);
      snprintf(b, sizeof b, "%s%s  %s", FW_GIT_SHA, FW_GIT_DIRTY ? " +" : "", FW_BUILD_DATE);  // "+": built from uncommitted changes
      addRow("Commit", b);
      snprintf(b, sizeof b, "Arduino %d.%d.%d, IDF %s", ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH, esp_get_idf_version());
      addRow("Platform", b);
      snprintf(b, sizeof b, "LovyanGFX %d.%d.%d", LGFX_VERSION_MAJOR, LGFX_VERSION_MINOR, LGFX_VERSION_PATCH);
      addRow("Display library", b);
      addRow("Touch chip", touchInfo());
      addRow("Storage", fmtMB(storageUsed()) + " of " + fmtMB(storageTotal()) + " MB");
      // The reading screen's clock speed (menus such as this one run at full
      // speed) and what one word costs at it; a word at 1000 wpm has 60 ms.
      addRow("Reading CPU", String(CPU_MHZ_READING) + " MHz" + (wordDrawUs ? ", " + String((wordDrawUs + 500) / 1000) + " ms a word" : String("")));
      break;
    case L_STATS: {
      listTitle = "Stats";
      addRow("Words read", String((unsigned long)settings.statWords));
      uint32_t mins = (uint32_t)(settings.statMs / 60000ULL);
      addRow("Reading time", fmtDuration(mins));
      uint32_t avg = settings.statMs > 5000 ? (uint32_t)(settings.statWords * 60000ULL / settings.statMs) : 0;
      snprintf(b, sizeof b, "%lu wpm", (unsigned long)avg);
      addRow("Average speed", b);
      addRow("This session", String(sessionWords) + " words");
      if (book.loaded) addRow("This book", String(pctOf(book.pos, book.wordCount)) + "%, " + fmtDuration(minutesLeft()) + " left");
      addRow(pendingConfirm == T_RESET ? "Choose again to reset" : "Reset stats", "", T_RESET, pendingConfirm == T_RESET ? C_RED : C_FG);
      break;
    }
  }
  if (sel >= (int)rows.size()) sel = max(0, (int)rows.size() - 1);
  scrollPx = constrain(scrollPx, 0, maxScroll());
}

static void ensureSelVisible() {
  int h = rowH();
  if (sel * h < scrollPx) scrollPx = sel * h;
  if ((sel + 1) * h > scrollPx + LIST_AREA_H) scrollPx = (sel + 1) * h - LIST_AREA_H;
  scrollPx = constrain(scrollPx, 0, maxScroll());
}

// selId: the row to highlight (0 = first). Going back passes the row that led
// into the list being left, so the highlight returns to where it was.
static void openList(ListKind k, int selId = 0) {
  listKind = k;
  sel = 0; scrollPx = 0; pendingConfirm = -1;
  if (!libValid) { lib = listBooks(); libValid = true; }
  buildList();
  for (size_t i = 0; selId && i < rows.size(); i++) if (rows[i].id == selId) sel = i;
  if (k == L_CHAPTERS && book.loaded) sel = max(0, chapterAt(book.pos));
  if (k == L_LIBRARY && book.loaded)
    for (size_t i = 0; i < lib.size(); i++) if (lib[i].id == book.id) sel = i;
  scrollPx = (sel - 1) * rowH();  // highlighted row in the middle when there is room
  ensureSelVisible();
  screen = SCR_LIST;
  touchLock();
  dirty = true;
}

static void goReader() { screen = SCR_READER; touchLock(); dirty = true; }

static void drawInfoRow(const Row& r, int y) {  // About: label left, value right
  canvas.setFont(F_SMALL);
  int cy = y + INFO_ROW_H / 2;
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(C_DIM);
  canvas.drawString(r.l.c_str(), 10, cy);
  canvas.setTextDatum(textdatum_t::middle_right);
  canvas.setTextColor(C_FG);
  canvas.drawString(fitText(r.r, SCREEN_W - 30 - canvas.textWidth(r.l.c_str())).c_str(), SCREEN_W - 10, cy);
}

static void drawRow(const Row& r, int y, bool selected, bool pressed) {
  if (!r.id) selected = pressed = false;  // read-only rows don't look like controls
  bool lit = selected || pressed;
  if (pressed) canvas.fillRect(0, y, SCREEN_W, ROW_H - 1, C_PRESS);
  else if (selected) canvas.fillRect(0, y, SCREEN_W, ROW_H - 1, C_SEL);
  canvas.drawFastHLine(8, y + ROW_H - 1, SCREEN_W - 16, C_DARK);
  int cy = y + ROW_H / 2;
  if (r.style == ROW_STEPPER) {  // [ - ]  label / value  [ + ]
    uint16_t box = lit ? C_BG : C_BTN;
    canvas.fillRoundRect(8, y + 6, 64, ROW_H - 13, 6, box);
    canvas.fillRoundRect(SCREEN_W - 72, y + 6, 64, ROW_H - 13, 6, box);
    iconMinus(40, cy - 1, 8, C_FG);
    iconPlus(SCREEN_W - 40, cy - 1, 8, C_FG);
    canvas.setTextDatum(textdatum_t::middle_center);
    canvas.setFont(F_SMALL);
    canvas.setTextColor(lit ? C_LIGHT : C_DIM);
    canvas.drawString(r.l.c_str(), SCREEN_W / 2, y + 12);
    canvas.setFont(F_TEXT);
    canvas.setTextColor(C_FG);
    canvas.drawString(r.r.c_str(), SCREEN_W / 2, y + 33);
    return;
  }
  int right = SCREEN_W - 12;  // right edge of whatever sits at the end of the row
  if (r.style == ROW_CHEVRON) {
    iconChevron(SCREEN_W - 16, cy, 7, false, lit ? C_LIGHT : C_DIM);
    right = SCREEN_W - 30;
  } else if (r.style == ROW_DELETE) {  // a visible button, as wide as the area that responds
    if (pendingConfirm == r.id) {
      drawButton(SCREEN_W - 84, y + 8, 76, ROW_H - 17, "Delete?", C_RED);
      right = SCREEN_W - 92;
    } else {
      drawButton(SCREEN_W - 54, y + 8, 46, ROW_H - 17, nullptr, lit ? C_BG : C_BTN);
      iconX(SCREEN_W - 31, cy - 1, 5, C_RED);
      right = SCREEN_W - 62;
    }
  }
  canvas.setFont(F_TEXT);
  if (r.r.length()) {
    canvas.setTextDatum(textdatum_t::middle_right);
    canvas.setTextColor(r.rc == C_DIM && lit ? C_LIGHT : r.rc);  // grey on blue is hard to read
    canvas.drawString(r.r.c_str(), right, cy);
    right -= canvas.textWidth(r.r.c_str()) + 10;
  }
  int lw = right - 10;
  canvas.setTextDatum(textdatum_t::middle_left);
  canvas.setTextColor(r.lc);
  canvas.drawString(fitText(r.l, lw).c_str(), 10, r.sub.length() ? y + 14 : cy);
  if (r.sub.length()) {
    canvas.setFont(F_SMALL);
    canvas.setTextColor(lit ? C_LIGHT : C_DIM);
    canvas.drawString(fitText(r.sub, lw).c_str(), 10, y + 38);
  }
}

static void renderList() {
  canvas.fillScreen(C_BG);
  canvas.setClipRect(0, HEADER_H, SCREEN_W, LIST_AREA_H);
  int n = rows.size(), h = rowH();
  for (int i = scrollPx / h; i < n; i++) {
    int y = HEADER_H + i * h - scrollPx;
    if (y >= SCREEN_H) break;
    if (listKind == L_ABOUT) drawInfoRow(rows[i], y + 2);
    else drawRow(rows[i], y, i == sel, i == pressRow);
  }
  if (n * h > LIST_AREA_H) {  // scroll bar
    int th = max(12, LIST_AREA_H * LIST_AREA_H / (n * h));
    int ty = HEADER_H + (LIST_AREA_H - th) * scrollPx / maxScroll();
    canvas.fillRect(SCREEN_W - 3, ty, 3, th, C_DIM);
  }
  canvas.clearClipRect();
  if (listKind != L_MAIN) {
    drawButton(2, 2, 66, 22, nullptr, pressBack ? C_PRESS : C_BTN);
    iconChevron(13, 13, 5, true, C_FG);
    canvas.setFont(F_SMALL);
    canvas.setTextDatum(textdatum_t::middle_left);
    canvas.setTextColor(C_FG);
    canvas.drawString("Back", 23, 13);
  }
  canvas.setFont(F_TITLE);
  canvas.setTextColor(C_FG);
  canvas.setTextDatum(textdatum_t::middle_center);
  // centred in the space the Back button and the battery leave
  canvas.drawString(listTitle.c_str(), listKind == L_MAIN ? SCREEN_W / 2 : (70 + SCREEN_W - 32) / 2, 13);
  drawBattery(SCREEN_W - 4, 7);
  drawToast();
}

static void enterWifi();
static void enterSleep(const char* why = nullptr);

static void listBack() {
  switch (listKind) {
    case L_MAIN: return;  // the menu is home; don't drop back into the book
    case L_ABOUT: openList(L_DEVICE, D_ABOUT); return;
    case L_DEVICE: openList(L_SETTINGS, S_DEVICE); return;
    case L_LIBRARY: openList(L_MAIN, M_LIB); return;
    case L_CHAPTERS: openList(L_MAIN, M_CHAP); return;
    case L_BOOKMARKS: openList(L_MAIN, M_BM); return;
    case L_SETTINGS: openList(L_MAIN, M_SET); return;
    case L_STATS: openList(L_MAIN, M_STATS); return;
  }
}

// x = touch x, or -1 for a button press
static void listActivate(int idx, int x) {
  if (idx < 0 || idx >= (int)rows.size()) return;
  int id = rows[idx].id;
  if (idx != sel && pendingConfirm >= 0) { pendingConfirm = -1; sel = idx; buildList(); }
  sel = idx;
  dirty = true;
  if (id == 0) return;
  switch (listKind) {
    case L_MAIN:
      if (id != M_SLEEP) pendingConfirm = -1;
      switch (id) {
        case M_CONT: goReader(); break;
        case M_PREV: {
          uint32_t back = book.prev;
          book.prev = book.pos;  // choosing it again returns here
          jumpTo(back);
          saveBookState();
          goReader();
          break;
        }
        case M_VIEW: setPageView(!book.page, true); goReader(); break;
        case M_LIB: openList(L_LIBRARY); break;
        case M_CHAP: openList(L_CHAPTERS); break;
        case M_BM: openList(L_BOOKMARKS); break;
        case M_WIFI: enterWifi(); break;
        case M_SET: openList(L_SETTINGS); break;
        case M_STATS: openList(L_STATS); break;
        case M_SLEEP:
          if (pendingConfirm == M_SLEEP) { pendingConfirm = -1; enterSleep(); }
          else { pendingConfirm = M_SLEEP; buildList(); }
          break;
      }
      return;
    case L_LIBRARY: {
      const BookInfo bi = lib[id - 1];
      if (book.loaded && bi.id == book.id) { goReader(); return; }
      if (book.loaded) { saveBookState(); syncLibPos(); }
      canvas.fillScreen(C_BG);
      canvas.setFont(F_TEXT);
      canvas.setTextColor(C_FG);
      canvas.setTextDatum(textdatum_t::middle_center);
      canvas.drawString("Opening...", SCREEN_W / 2, SCREEN_H / 2);
      canvas.pushSprite(0, 0);
      if (openBook(bi.id)) goReader();
      else { toast("Could not open book"); libValid = false; openList(L_LIBRARY); }
      return;
    }
    case L_CHAPTERS:
      jumpFromMenu(book.chapters[id - 1].word);
      goReader();
      return;
    case L_BOOKMARKS: {
      bool del = (x >= SCREEN_W - (pendingConfirm == id ? 92 : 64));  // the drawn button, with some margin
      if (del) {
        if (pendingConfirm == id) {
          book.bookmarks.erase(book.bookmarks.begin() + (id - 1));
          saveBookState();
          pendingConfirm = -1;
          toast("Bookmark deleted");
        } else pendingConfirm = id;
        buildList();
        ensureSelVisible();
        return;
      }
      jumpFromMenu(book.bookmarks[id - 1]);
      goReader();
      return;
    }
    case L_SETTINGS:
      switch (id) {
        case S_WPM:  // touch: left third slower, right third faster; button: step up and wrap
          if (x < 0) settings.wpm = settings.wpm + WPM_STEP > WPM_MAX ? WPM_MIN : settings.wpm + WPM_STEP;
          else if (x < SCREEN_W / 3) settings.wpm = max(WPM_MIN, (int)settings.wpm - WPM_STEP);
          else if (x >= SCREEN_W * 2 / 3) settings.wpm = min(WPM_MAX, (int)settings.wpm + WPM_STEP);
          break;
        case S_SIZE: settings.fontSize = (settings.fontSize + 1) % 3; break;
        case S_PAUSE: settings.pausePage = !settings.pausePage; break;
        case S_PGSIZE: settings.pageSize = (settings.pageSize + 1) % 2; break;
        case S_DEVICE: openList(L_DEVICE); return;
      }
      saveSettings();
      buildList();
      return;
    case L_DEVICE: {
      int prevConfirm = pendingConfirm;
      pendingConfirm = -1;
      switch (id) {
        case D_BRIGHT: settings.brightIdx = (settings.brightIdx + 1) % 4; applyDisplaySettings(); break;
        case D_SLEEP: settings.sleepIdx = (settings.sleepIdx + 1) % 6; break;
        case D_FLIP: settings.flip = !settings.flip; applyDisplaySettings(); touchLock(); break;
        case D_SWAP: settings.swapButtons = !settings.swapButtons; break;
        case D_WIFI: toast("Set Wi-Fi on the upload page", 2000); break;
        case D_FORGET:
          if (prevConfirm == D_FORGET) { settings.wifiSsid = ""; settings.wifiPass = ""; toast("Wi-Fi forgotten"); }
          else pendingConfirm = D_FORGET;
          break;
        case D_ABOUT: openList(L_ABOUT); return;
      }
      saveSettings();
      buildList();
      return;
    }
    case L_STATS:
      if (id == T_RESET) {
        if (pendingConfirm == T_RESET) {
          settings.statWords = 0; settings.statMs = 0; sessionWords = 0;
          saveStats();
          pendingConfirm = -1;
          toast("Stats reset");
        } else pendingConfirm = T_RESET;
        buildList();
      }
      return;
    default:
      return;
  }
}

static int rowAt(int y) {
  if (y < HEADER_H) return -1;
  int i = (y - HEADER_H + scrollPx) / rowH();
  return i < (int)rows.size() ? i : -1;
}

static void listEvent(const Event& e) {
  int n = rows.size();
  switch (e.t) {
    case EV_B_SHORT: {  // next row that does something; read-only rows are skipped
      if (!n) break;
      int k = sel;
      do { k = (k + 1) % n; } while (k != sel && !rows[k].id);
      if (k <= sel && !rows[0].id && scrollPx > 0) k = 0;  // wrapped: bring the top of the list back into view
      sel = k;
      if (pendingConfirm >= 0) { pendingConfirm = -1; buildList(); }  // moving off a row withdraws its "again to confirm"
      ensureSelVisible();
      dirty = true;
      break;
    }
    case EV_A_SHORT: listActivate(sel, -1); break;
    case EV_A_LONG: listBack(); break;
    case EV_B_LONG:  // context action: delete selected bookmark (press twice)
      if (listKind == L_BOOKMARKS) listActivate(sel, SCREEN_W - 1);
      break;
    case EV_HOME: listBack(); break;
    case EV_T_DOWN:  // show what the finger is on; it only fires if lifted without moving
      pressBack = listKind != L_MAIN && e.y < HEADER_H && e.x < BACK_W;
      pressRow = pressBack ? -1 : rowAt(e.y);
      if (pressRow >= 0 && !rows[pressRow].id) pressRow = -1;
      dirty = true;
      break;
    case EV_TAP: {
      bool back = pressBack;
      int row = pressRow;
      clearPress();
      if (back) listBack();
      else if (row >= 0) listActivate(row, e.x);
      break;
    }
    case EV_T_DRAG: {  // the list follows the finger
      clearPress();
      int was = scrollPx;
      scrollPx = constrain(scrollPx - e.dy, 0, maxScroll());
      if (scrollPx == was) break;
      // keep the highlight on a row that is fully in view, for the buttons
      int first = (scrollPx + rowH() - 1) / rowH(), last = (scrollPx + LIST_AREA_H) / rowH() - 1;
      sel = constrain(sel, first, max(first, min(n - 1, last)));
      dirty = true;
      break;
    }
    case EV_SW_RIGHT: clearPress(); listBack(); break;
    default: clearPress(); break;  // hold, cancel, and swipes the drag already handled
  }
}

// ---------------------------------------------------------------------------
// Reader events
// ---------------------------------------------------------------------------
static void readerEvent(const Event& e) {
  if (!book.loaded) {
    if (e.t == EV_A_SHORT || e.t == EV_A_LONG || e.t == EV_B_SHORT || e.t == EV_B_LONG || e.t == EV_TAP || e.t == EV_HOME) openList(L_MAIN);
    return;
  }
  if (playing) {
    // Touch is deliberately inert while the words are running. Only a full
    // swipe up or down (speed) gets through; pausing is the KEY button.
    switch (e.t) {
      case EV_A_SHORT:
        if (settings.pausePage) book.page = true;  // saved by stopPlay
        stopPlay();
        break;
      case EV_A_LONG: addBookmark(); break;
      case EV_B_SHORT: rewindSentence(); break;
      case EV_B_LONG: stopPlay(); openList(L_MAIN, M_CONT); break;
#if TOUCH_SPEED_WHILE_PLAYING
      case EV_SW_UP: changeWpm(WPM_STEP); break;
      case EV_SW_DOWN: changeWpm(-WPM_STEP); break;
#endif
      default: break;
    }
    return;
  }
  if (book.page) {
    // Page mode. The buttons turn pages; holding the play button goes back to
    // one word at a time from this page. Taps never turn a page.
    switch (e.t) {
      case EV_A_SHORT: case EV_SW_LEFT: pageTurn(1); break;
      case EV_B_SHORT: case EV_SW_RIGHT: pageTurn(-1); break;
      case EV_A_LONG: startPlay(); break;
      case EV_B_LONG:
      case EV_HOME: openList(L_MAIN, M_CONT); break;
      case EV_HOLD: addBookmark(); break;
      case EV_TAP: pgInfoUntil = pgInfoUntil ? 0 : millis() + PAGE_INFO_MS; dirty = true; break;
      default: break;
    }
    return;
  }
  switch (e.t) {
    case EV_A_SHORT: startPlay(); break;
    case EV_A_LONG: addBookmark(); break;
    case EV_B_SHORT: rewindSentence(); break;
    case EV_B_LONG:
    case EV_HOME: openList(L_MAIN, M_CONT); break;
    case EV_T_DOWN: pressBtn = pausedBtnAt(e.x, e.y); if (pressBtn) dirty = true; break;
    case EV_TAP: {
      // A tap on the text does nothing: pausing and resuming are on the KEY button.
      int b = pressBtn;
      clearPress();
      if (b == 1) openList(L_MAIN, M_CONT);
      else if (b == 2) addBookmark();
      else if (b == 3) { setPageView(true, true); touchLock(); }
      break;
    }
    case EV_HOLD: {
      bool onButton = pressBtn != 0;
      clearPress();
      if (!onButton) addBookmark();
      break;
    }
    case EV_SW_UP: clearPress(); changeWpm(WPM_STEP); break;
    case EV_SW_DOWN: clearPress(); changeWpm(-WPM_STEP); break;
    case EV_SW_LEFT: clearPress(); rewindSentence(); break;
    case EV_SW_RIGHT: clearPress(); forwardSentence(); break;
    default: clearPress(); break;
  }
}

// ---------------------------------------------------------------------------
// Wi-Fi upload screen
// ---------------------------------------------------------------------------
static void renderWifiStatus(const char* status) {
  canvas.fillScreen(C_BG);
  if (status) {  // starting or stopping: a title and one line
    canvas.setTextDatum(textdatum_t::top_center);
    canvas.setTextColor(C_FG);
    canvas.setFont(F_TITLE);
    canvas.drawString("Wi-Fi upload", SCREEN_W / 2, 4);
    canvas.setFont(F_TEXT);
    canvas.drawString(fitText(status, SCREEN_W - 12).c_str(), SCREEN_W / 2, 70);
    canvas.pushSprite(0, 0);
    return;
  }
  // Left: a QR code, as large as the screen allows so it scans at arm's
  // length. In hotspot mode it joins the phone to the hotspot; on a home
  // network it opens the page. Right: the same details to type by hand.
  // 145 px gives the hotspot code (29 modules) 5 px per module; the white
  // margin around it is the quiet zone a scanner needs.
  const int QR = 145, QM = 10, QX = 2 + QM, QY = (SCREEN_H - QR) / 2, TX = QX + QR + QM + 8, TW = SCREEN_W - TX - 2;
  String qr = webIsAP() ? "WIFI:T:WPA;S:" AP_SSID ";P:" + settings.apPass + ";;" : "http://" + webIP();
  canvas.fillRect(QX - QM, QY - QM, QR + 2 * QM, QR + 2 * QM, C_FG);  // quiet zone
  canvas.qrcode(qr.c_str(), QX, QY, QR);
  canvas.setTextDatum(textdatum_t::top_left);
  auto label = [&](const char* s, int y) { canvas.setFont(F_SMALL); canvas.setTextColor(C_DIM); canvas.drawString(s, TX, y); };
  auto value = [&](const String& s, int y) {
    canvas.setFont(F_TEXT);
    if (canvas.textWidth(s.c_str()) > TW) canvas.setFont(F_SMALL);
    canvas.setTextColor(C_FG);
    canvas.drawString(fitText(s, TW).c_str(), TX, y);
  };
  if (webIsAP()) {
    label("1. Scan or join", 6);
    value(AP_SSID, 23);
    label("Password", 48);
    value(settings.apPass, 65);
    label("2. Browse to", 90);
    value(webIP(), 107);
  } else {
    label("Connected to", 6);
    value(settings.wifiSsid, 23);
    label("Scan or open", 48);
    value(webIP(), 65);
    label("or", 90);
    value(MDNS_NAME ".local", 107);
  }
  canvas.setFont(F_SMALL);
  if (webLastEvent().length()) {
    canvas.setTextColor(C_GREEN);
    canvas.drawString(fitText(webLastEvent(), TW).c_str(), TX, 132);
  } else if (webIsAP() && webStaCount() > 0) {
    canvas.setTextColor(C_GREEN);
    canvas.drawString("Phone connected", TX, 132);
  } else if (webIsAP() && webJoinFailed()) {
    canvas.setTextColor(C_RED);
    canvas.drawString(fitText("Can't join " + settings.wifiSsid, TW).c_str(), TX, 132);
  }
  canvas.setTextColor(C_DIM);
  canvas.drawString("Hold button: done", TX, 150);
  canvas.pushSprite(0, 0);
}

static void enterWifi() {
  stopPlay();
  wifiReopen = book.loaded ? book.id : "";
  if (book.loaded) saveBookState();
  closeBook();  // frees PSRAM; reopened afterwards so a re-uploaded book is picked up
  screen = SCR_WIFI;
  touchLock();
  String s = settings.wifiSsid.length() ? "Joining " + settings.wifiSsid + "..." : String("Starting hotspot...");
  renderWifiStatus(s.c_str());
  webStart();
  lastWebEv = webEventCount();
  dirty = true;
}

static void exitWifi() {
  renderWifiStatus("Stopping Wi-Fi...");
  webStop();
  storageSweep();    // an upload that never got its second half would otherwise hold its space until restart
  libValid = false;  // books may have been added or deleted
  if (wifiReopen.length() && bookExists(wifiReopen)) openBook(wifiReopen);
  else if (settings.lastBook.length() && bookExists(settings.lastBook)) openBook(settings.lastBook);
  openList(L_LIBRARY);
}

// ---------------------------------------------------------------------------
// Sleep
// ---------------------------------------------------------------------------
// KEY (GPIO14) wakes the reader: ext0 fires while it reads LOW. If KEY is held
// down when the reader goes to sleep (a key in a pocket, a case cover pressing
// on it), arming that wake would bring the reader straight back up, and
// waiting for the release would keep the screen lit for as long as it is held.
// So after KEY_RELEASE_WAIT_MS a held KEY counts as stuck, and sleep takes two
// stages:
//   1. sleep with ext0 armed for HIGH, which wakes when KEY is let go;
//   2. on that wake, before the display is powered, arm ext0 for LOW again
//      and go straight back to sleep (stuckKeyWake, first thing in setup).
// However long KEY stays down, the reader stays asleep with the screen off and
// never wakes on a timer, and the next real press wakes it as usual.
static const uint32_t SLEEP_AWAIT_RELEASE = 0x4B455955;  // marks stage 1 in RTC memory, which deep sleep keeps
static RTC_DATA_ATTR uint32_t sleepStage = 0;

// Waits until KEY has read up for `ms` without a break. False if that hasn't
// happened within `limit` ms.
static bool keySettlesUp(uint32_t ms, uint32_t limit) {
  uint32_t t0 = millis(), upSince = t0;
  while (millis() - t0 < limit) {
    if (digitalRead(PIN_BUTTON_2) == LOW) upSince = millis();
    else if (millis() - upSince >= ms) return true;
    delay(5);
  }
  return false;
}

// Deep sleep, woken by KEY going down or, with awaitRelease, by KEY coming up.
// ext0 is level-triggered, so a change that lands just before this still wakes.
[[noreturn]] static void deepSleep(bool awaitRelease) {
  rtc_gpio_pullup_en((gpio_num_t)PIN_BUTTON_2);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BUTTON_2);
  sleepStage = awaitRelease ? SLEEP_AWAIT_RELEASE : 0;
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BUTTON_2, awaitRelease ? 1 : 0);  // LOW: as LilyGO's Sleep example
  esp_deep_sleep_start();
}

// Stage 2: woken because a stuck KEY was let go. Re-arm for a press and sleep
// again, with the display and backlight never switched on. Returns on any
// other start (a KEY press, reset, power on).
static void stuckKeyWake() {
  bool released = sleepStage == SLEEP_AWAIT_RELEASE && esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0;
  sleepStage = 0;
  if (!released) return;
  pinMode(PIN_BUTTON_2, INPUT_PULLUP);
  // Let the release stop bouncing. KEY down again means it is still being
  // pressed, or rattling: keep waiting for a clean release.
  deepSleep(!keySettlesUp(50, 300));
}

static void enterSleep(const char* why) {
  stopPlay();
  if (screen == SCR_WIFI) webStop();
  saveBookState();
  saveSettings();
  saveStats();
  canvas.fillScreen(C_BG);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setFont(F_TEXT);
  canvas.setTextColor(why ? C_RED : C_FG);
  canvas.drawString(why ? why : "Sleeping", SCREEN_W / 2, 70);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  // Only the KEY button can wake the reader, whatever "Swap buttons" says.
  canvas.drawString(keyIsTop() ? "Press the top button to wake" : "Press the bottom button to wake", SCREEN_W / 2, 100);
  canvas.pushSprite(0, 0);
  delay(why ? 2500 : 1200);
  // Wait for KEY to be let go so the wake doesn't fire at once, but not for ever.
  bool stuck = !keySettlesUp(50, KEY_RELEASE_WAIT_MS);
  touchSleep();
  tft.setBrightness(0);
  tft.sleep();
  digitalWrite(PIN_POWER_ON, LOW);
  deepSleep(stuck);
}

// ---------------------------------------------------------------------------
// Setup / loop
// ---------------------------------------------------------------------------
// Extra ST7789 init used by LilyGO for newer panels (LCD_MODULE_CMD_1 in their examples).
struct LcdCmd { uint8_t cmd; uint8_t data[14]; uint8_t len; };
static const LcdCmd LCD_INIT[] = {
    {0x11, {0}, 0 | 0x80},
    {0x3A, {0x05}, 1},
    {0xB2, {0x0B, 0x0B, 0x00, 0x33, 0x33}, 5},
    {0xB7, {0x75}, 1},
    {0xBB, {0x28}, 1},
    {0xC0, {0x2C}, 1},
    {0xC2, {0x01}, 1},
    {0xC3, {0x1F}, 1},
    {0xC6, {0x13}, 1},
    {0xD0, {0xA7}, 1},
    {0xD0, {0xA4, 0xA1}, 2},
    {0xD6, {0xA1}, 1},
    {0xE0, {0xF0, 0x05, 0x0A, 0x06, 0x06, 0x03, 0x2B, 0x32, 0x43, 0x36, 0x11, 0x10, 0x2B, 0x32}, 14},
    {0xE1, {0xF0, 0x08, 0x0C, 0x0B, 0x09, 0x24, 0x2B, 0x22, 0x43, 0x38, 0x15, 0x16, 0x2F, 0x37}, 14},
};

static void lcdExtraInit() {
  for (const auto& c : LCD_INIT) {
    tft.startWrite();
    tft.writeCommand(c.cmd);
    for (int j = 0; j < (c.len & 0x7F); j++) tft.writedata(c.data[j]);
    tft.endWrite();
    if (c.len & 0x80) delay(120);
  }
}

void setup() {
  stuckKeyWake();  // before anything is powered: may go straight back to sleep
  pinMode(PIN_POWER_ON, OUTPUT);
  digitalWrite(PIN_POWER_ON, HIGH);
  Serial.begin(115200);
  initButtons();
  loadSettings();

  tft.init();
  lcdExtraInit();
  applyDisplaySettings();
  tft.fillScreen(TFT_BLACK);

  canvas.setPsram(true);
  canvas.setColorDepth(16);
  if (!canvas.createSprite(SCREEN_W, SCREEN_H)) {
    canvas.setPsram(false);
    canvas.createSprite(SCREEN_W, SCREEN_H);
  }
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_BAT_VOLT, ADC_11db);
  readBattery(true);

  canvas.fillScreen(C_BG);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setFont(F_BIG);
  canvas.setTextColor(C_FG);
  canvas.drawString("RSVP Reader", SCREEN_W / 2, SCREEN_H / 2 - 10);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.drawString(("v" + fwVersionFull()).c_str(), SCREEN_W / 2, SCREEN_H / 2 + 20);
  canvas.pushSprite(0, 0);

  touchOK = touchBegin();
  if (!storageBegin()) toast("Storage error", 3000);

  if (settings.lastBook.length() && bookExists(settings.lastBook)) openBook(settings.lastBook);
  openList(L_MAIN);
  if (lib.empty()) toast("Add a book with Wi-Fi upload", 3000);
  lastInput = millis();
}

void loop() {
  uint32_t now = millis();
  pollButtons();
  pollTouch();

  Event e;
  while (popEv(e)) {
    lastInput = millis();
    switch (screen) {
      case SCR_READER: readerEvent(e); break;
      case SCR_LIST: listEvent(e); break;
      case SCR_WIFI:
        // A tap or short press used to stop the hotspot. Ignore those so the
        // network stays up while a phone is trying to join. Hold a button to leave.
        if (e.t == EV_A_LONG || e.t == EV_B_LONG) exitWifi();
        break;
    }
  }

  if (screen == SCR_WIFI) {
    webLoop();
    if (webEventCount() != lastWebEv) { lastWebEv = webEventCount(); dirty = true; }
    static uint32_t wifiUi = 0;
    static int wifiSta = -1;
    if (millis() - wifiUi > 1000 || webStaCount() != wifiSta) {
      wifiUi = millis();
      wifiSta = webStaCount();
      dirty = true;
    }
    lastInput = millis();  // never auto-sleep during uploads
    // ...but don't leave the radio and the upload page up for ever either.
    if (webIdleMs() > WIFI_IDLE_MS) {
      exitWifi();
      toast("Wi-Fi closed after 10 min idle", 4000);
    }
  }

  // Advance words
  if (screen == SCR_READER && playing && (int32_t)(now - nextAt) >= 0) {
    if (book.pos + 1 >= book.wordCount) {
      stopPlay();
      toast("The end", 2500);
    } else {
      book.pos++;
      settings.statWords++;
      sessionWords++;
      uint32_t d = wordDelay(book.pos);
      nextAt = (now - nextAt > 250) ? now + d : nextAt + d;
      dirty = true;
      if (now - lastSave > SAVE_EVERY_MS) { saveBookState(); lastSave = now; }
    }
  }
  if (playing) lastInput = millis();

  if (toastUntil && (int32_t)(millis() - toastUntil) > 0) { toastUntil = 0; dirty = true; }
  if (wpmUntil && (int32_t)(millis() - wpmUntil) > 0) { wpmUntil = 0; dirty = true; }
  if (pgInfoUntil && (int32_t)(millis() - pgInfoUntil) > 0) { pgInfoUntil = 0; dirty = true; }
  int prevLook = batteryLook();
  readBattery();
  if (batteryLook() != prevLook) {
    if (!playing) dirty = true;
    if ((prevLook < 0) != usbPower) {  // cable in or out: say so
      char b[28];
      snprintf(b, sizeof b, "On battery, %d%%", batteryPct());
      toast(usbPower ? "Charging" : b, 2000);
    }
  }

  // Clock speed follows the screen. Everything slow (opening a book, starting
  // Wi-Fi) is started from a menu, so it has already run at full speed.
  static bool cpuSlow = false;
  bool wantSlow = screen == SCR_READER;
  if (wantSlow != cpuSlow) {
    cpuSlow = wantSlow;
    setCpuFrequencyMhz(cpuSlow ? CPU_MHZ_READING : CPU_MHZ_FAST);
  }

  if (dirty) {
    dirty = false;
    uint32_t t0 = micros();
    switch (screen) {
      case SCR_READER: renderReader(); break;
      case SCR_LIST: renderList(); break;
      case SCR_WIFI: renderWifiStatus(nullptr); break;
    }
    if (screen != SCR_WIFI) canvas.pushSprite(0, 0);
    if (screen == SCR_READER && playing) wordDrawUs = micros() - t0;
  }

  // lastInput is stamped with millis() while handling events, which can be a
  // millisecond or more later than `now` from the top of this pass. Measuring
  // idle time against `now` wrapped below zero and put the reader to sleep on
  // input, so read the clock again here.
  uint16_t sm = SLEEP_MIN[settings.sleepIdx];
  uint32_t idle = millis() - lastInput;
  if (sm && !playing && screen != SCR_WIFI && idle > (uint32_t)sm * 60000UL) enterSleep();

  // A cell this low is nearly empty; stop before it is run flat. This applies
  // in Wi-Fi mode too: an interrupted upload leaves the old copy intact.
  if (batLowReads >= BAT_CUTOFF_READS) enterSleep("Battery low - please charge");

  delay(playing ? 1 : 5);
}
