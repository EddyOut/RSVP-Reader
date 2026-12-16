// RSVP Reader v1 for the LilyGO T-Display-S3 (touch).
// One word at a time, red focus letter at a fixed position, books from EPUB via Wi-Fi.
#include <Arduino.h>
#include <esp_sleep.h>
#include <driver/rtc_io.h>
#include <algorithm>
#include "lgfx_tdisplay.h"
#include "app.h"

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
static constexpr uint16_t C_DIM = rgb(120, 120, 120);
static constexpr uint16_t C_DARK = rgb(40, 40, 40);
static constexpr uint16_t C_ACC = rgb(255, 170, 40);
static constexpr uint16_t C_SEL = rgb(28, 56, 104);
static constexpr uint16_t C_GREEN = rgb(80, 200, 90);
static constexpr uint16_t C_BTN = rgb(55, 55, 55);

static const uint16_t SLEEP_MIN[] = {1, 2, 5, 10, 30, 0};  // 0 = never
static const uint8_t BRIGHT[] = {40, 90, 160, 255};
static const char* SIZE_NAMES[] = {"Small", "Medium", "Large"};
static const lgfx::IFont* WORD_FONTS[] = {&fonts::DejaVu40, &fonts::DejaVu56, &fonts::DejaVu72};
static const lgfx::IFont* F_SMALL = &fonts::DejaVu12;
static const lgfx::IFont* F_TEXT = &fonts::DejaVu18;
static const lgfx::IFont* F_BIG = &fonts::DejaVu24;
static const int PROG_H = 3;
static const int HEADER_H = 26;
static const int ROW_H = 28;
static const int VISIBLE_ROWS = (SCREEN_H - HEADER_H - 2) / ROW_H;  // 5

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------
enum EvType : uint8_t { EV_A_SHORT = 1, EV_A_LONG, EV_B_SHORT, EV_B_LONG, EV_TAP, EV_HOLD, EV_SW_UP, EV_SW_DOWN, EV_SW_LEFT, EV_SW_RIGHT };
struct Event { EvType t; int16_t x, y, d; };
static Event evq[16];
static uint8_t evHead = 0, evTail = 0;
static void pushEv(EvType t, int16_t x = 0, int16_t y = 0, int16_t d = 0) {
  uint8_t n = (evHead + 1) & 15;
  if (n == evTail) return;
  evq[evHead] = {t, x, y, d};
  evHead = n;
}
static bool popEv(Event& e) {
  if (evHead == evTail) return false;
  e = evq[evTail];
  evTail = (evTail + 1) & 15;
  return true;
}

// Buttons: btns[0] = KEY (GPIO14), btns[1] = BOOT (GPIO0).
// Logical A = top = play/pause, B = bottom = rewind. "Swap buttons" flips them.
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

// Touch
static bool touchOK = false;
static int16_t lastRawX = -1, lastRawY = -1, lastTX = -1, lastTY = -1;
static bool tDown = false, tLong = false;
static int16_t tx0, ty0, tx1, ty1;
static uint32_t tt0 = 0, tSeen = 0, tPoll = 0;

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
  if (now - tPoll < 12) return;
  tPoll = now;
  int16_t rx, ry, sx, sy;
  if (touchRead(rx, ry)) {
    mapTouch(rx, ry, sx, sy);
    lastRawX = rx; lastRawY = ry; lastTX = sx; lastTY = sy;
    tSeen = now;
    if (!tDown) { tDown = true; tLong = false; tx0 = tx1 = sx; ty0 = ty1 = sy; tt0 = now; }
    else { tx1 = sx; ty1 = sy; }
    if (!tLong && now - tt0 >= LONG_PRESS_MS && abs(tx1 - tx0) < 16 && abs(ty1 - ty0) < 16) {
      tLong = true;
      pushEv(EV_HOLD, tx0, ty0);
    }
  } else if (tDown && now - tSeen > 60) {
    tDown = false;
    if (tLong) return;
    int dx = tx1 - tx0, dy = ty1 - ty0;
    if (abs(dy) >= 30 && abs(dy) > abs(dx)) pushEv(dy < 0 ? EV_SW_UP : EV_SW_DOWN, tx0, ty0, abs(dy));
    else if (abs(dx) >= 40) pushEv(dx < 0 ? EV_SW_LEFT : EV_SW_RIGHT, tx0, ty0, abs(dx));
    else pushEv(EV_TAP, tx0, ty0);
  }
}

// ---------------------------------------------------------------------------
// Battery
// ---------------------------------------------------------------------------
static uint32_t batMv = 0, batT = 0;
static void readBattery(bool force = false) {
  if (!force && millis() - batT < 10000) return;
  batT = millis();
  uint32_t s = 0;
  for (int i = 0; i < 8; i++) s += analogReadMilliVolts(PIN_BAT_VOLT);
  batMv = s / 8 * 2;  // 1/2 divider
}
static int batteryPct() {
  static const uint16_t mv[] = {3300, 3600, 3700, 3800, 3900, 4000, 4100, 4200};
  static const uint8_t pc[] = {0, 10, 30, 50, 65, 80, 92, 100};
  if (batMv <= mv[0]) return 0;
  for (int i = 1; i < 8; i++)
    if (batMv <= mv[i]) return pc[i - 1] + (int)(batMv - mv[i - 1]) * (pc[i] - pc[i - 1]) / (mv[i] - mv[i - 1]);
  return 100;
}
static void drawBattery(int xr, int y) {  // xr = right edge
  canvas.setFont(F_SMALL);
  if (batMv > 4400) {  // USB power (no battery or charging)
    canvas.setTextDatum(textdatum_t::top_right);
    canvas.setTextColor(C_DIM);
    canvas.drawString("USB", xr, y);
    return;
  }
  int p = batteryPct();
  int x = xr - 24;
  canvas.drawRect(x, y, 22, 11, C_DIM);
  canvas.fillRect(x + 22, y + 3, 2, 5, C_DIM);
  int w = 18 * p / 100;
  canvas.fillRect(x + 2, y + 2, w, 7, p <= 20 ? C_RED : C_GREEN);
}

// ---------------------------------------------------------------------------
// UI state
// ---------------------------------------------------------------------------
enum Screen { SCR_READER, SCR_LIST, SCR_WIFI, SCR_TOUCHTEST };
enum ListKind { L_MAIN, L_LIBRARY, L_CHAPTERS, L_BOOKMARKS, L_SETTINGS, L_STATS };
struct Row { String l, r; uint16_t lc, rc; int id; };

static Screen screen = SCR_READER;
static ListKind listKind = L_MAIN;
static std::vector<Row> rows;
static int sel = 0, topRow = 0, pendingConfirm = -1;
static std::vector<BookInfo> lib;
static String listTitle;

static bool playing = false;
static uint32_t nextAt = 0, playT0 = 0, lastSave = 0, lastInput = 0;
static int ramp = 0;
static bool dirty = true;
static String toastMsg;
static uint32_t toastUntil = 0, wpmUntil = 0;
static uint32_t sessionWords = 0;
static String wifiReopen;
static uint32_t lastWebEv = 0;

static void toast(const String& m, uint32_t ms = 1400) { toastMsg = m; toastUntil = millis() + ms; dirty = true; }

static String fmtDuration(uint32_t minutes) {
  char b[24];
  if (minutes >= 60) snprintf(b, sizeof b, "%luh %02lum", (unsigned long)(minutes / 60), (unsigned long)(minutes % 60));
  else snprintf(b, sizeof b, "%lum", (unsigned long)minutes);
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
  if (canvas.textWidth(s) <= maxw) return s;
  String t = s;
  while (t.length() > 1 && canvas.textWidth(t + "..") > maxw) t.remove(t.length() - 1);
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
  ramp = RAMP_WORDS;
  playT0 = millis();
  lastSave = millis();
  nextAt = millis() + wordDelay(book.pos);
  dirty = true;
}

static void stopPlay() {
  if (!playing) return;
  playing = false;
  settings.statMs += millis() - playT0;
  saveBookState();
  saveStats();
  dirty = true;
}

static void jumpTo(uint32_t w) {
  if (!book.loaded) return;
  book.pos = min(w, book.wordCount - 1);
  ramp = RAMP_WORDS;
  if (playing) nextAt = millis() + wordDelay(book.pos);
  dirty = true;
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

static void drawToast() {
  if (!toastUntil) return;
  canvas.setFont(F_TEXT);
  int w = canvas.textWidth(toastMsg) + 20;
  int x = (SCREEN_W - w) / 2, y = SCREEN_H - 40;
  canvas.fillRoundRect(x, y, w, 26, 6, C_SEL);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(C_FG);
  canvas.drawString(toastMsg, SCREEN_W / 2, y + 13);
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

  int fi = settings.fontSize, wp = 0, wo = 0, ws = 0, x0 = 0;
  for (; fi >= 0; fi--) {
    canvas.setFont(WORD_FONTS[fi]);
    wp = canvas.textWidth(pre); wo = canvas.textWidth(mid); ws = canvas.textWidth(suf);
    x0 = ORP_X - wp - wo / 2;
    if (x0 >= 2 && x0 + wp + wo + ws <= SCREEN_W - 2) break;
  }
  if (fi < 0) {  // very long word: smallest font, shift so it fits
    fi = 0;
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
  canvas.setFont(WORD_FONTS[settings.fontSize]);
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
  if (millis() < wpmUntil) { canvas.setFont(F_BIG); canvas.setTextColor(C_ACC); }
  else { canvas.setFont(F_SMALL); canvas.setTextColor(C_DIM); }
  canvas.drawString(b, 6, 4);
  drawBattery(SCREEN_W - 4, 4);
}

static void drawButton(int x, int y, int w, int h, const char* label, uint16_t bg) {
  canvas.fillRoundRect(x, y, w, h, 5, bg);
  canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setTextColor(C_FG);
  canvas.drawString(label, x + w / 2, y + h / 2 + 1);
}

// Surrounding sentence while paused, current word in red.
static void drawContext(int x0, int y0, int x1, int maxLines) {
  canvas.setFont(F_TEXT);
  int lh = canvas.fontHeight() + 4;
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

static void drawPaused() {
  drawButton(2, 2, 62, 22, "Menu", C_BTN);
  drawButton(SCREEN_W - 116, 2, 76, 22, "+ Bookmark", C_BTN);
  drawBattery(SCREEN_W - 4, 7);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.drawString(fitText(book.title, SCREEN_W - 196), 68 + (SCREEN_W - 196) / 2, 14);

  drawContext(8, 32, SCREEN_W - 8, 4);

  int ci = chapterAt(book.pos);
  char left[48], right[48];
  if (ci >= 0) snprintf(left, sizeof left, "Ch %d/%u   %d%%", ci + 1, (unsigned)book.chapters.size(), pctOf(book.pos, book.wordCount));
  else snprintf(left, sizeof left, "%d%%", pctOf(book.pos, book.wordCount));
  snprintf(right, sizeof right, "%s left   %u wpm", fmtDuration(minutesLeft()).c_str(), settings.wpm);
  canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::top_left);
  canvas.setTextColor(C_ACC);
  canvas.drawString(left, 8, 130);
  canvas.setTextDatum(textdatum_t::top_right);
  canvas.setTextColor(millis() < wpmUntil ? C_ACC : C_FG);
  canvas.drawString(right, SCREEN_W - 8, 130);
  if (ci >= 0) {
    canvas.setTextDatum(textdatum_t::top_left);
    canvas.setTextColor(C_DIM);
    canvas.drawString(fitText(book.chapters[ci].title, SCREEN_W - 16), 8, 147);
  }
}

static void drawNoBook() {
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setFont(F_BIG);
  canvas.setTextColor(C_ACC);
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
  else drawPaused();
  if (book.loaded) drawProgressBar();
  drawToast();
}

// ---------------------------------------------------------------------------
// Lists (menus)
// ---------------------------------------------------------------------------
enum { M_CONT = 1, M_LIB, M_CHAP, M_BM, M_WIFI, M_SET, M_STATS, M_SLEEP };
enum { S_WPM = 1, S_SIZE, S_SLEEP, S_BRIGHT, S_FLIP, S_SWAP, S_WIFI, S_FORGET, S_TOUCH, S_ABOUT };
enum { T_WORDS = 1, T_TIME, T_AVG, T_SESSION, T_BOOK, T_RESET };

static void addRow(const String& l, const String& r = "", int id = 0, uint16_t lc = C_FG, uint16_t rc = C_DIM) { rows.push_back({l, r, lc, rc, id}); }

static String bookmarkLabel(uint32_t p) {
  int ci = chapterAt(p);
  String s = String(pctOf(p, book.wordCount)) + "%  ";
  if (ci >= 0) s += "Ch " + String(ci + 1) + "  ";
  char w[64];
  String snip;
  for (uint32_t i = p; i < p + 4 && i < book.wordCount; i++) { wordText(i, w, sizeof w); snip += (snip.length() ? " " : "") + String(w); }
  return s + "\"" + snip + "\"";
}

static void buildList() {
  rows.clear();
  char b[48];
  switch (listKind) {
    case L_MAIN:
      listTitle = "Menu";
      if (book.loaded) addRow("Continue reading", String(pctOf(book.pos, book.wordCount)) + "%", M_CONT, C_ACC);
      addRow("Library", String(lib.size()) + (lib.size() == 1 ? " book" : " books"), M_LIB);
      if (book.loaded) addRow("Chapters", String(book.chapters.size()), M_CHAP);
      if (book.loaded) addRow("Bookmarks", String(book.bookmarks.size()), M_BM);
      addRow("Wi-Fi upload", "add books", M_WIFI);
      addRow("Settings", "", M_SET);
      addRow("Stats", "", M_STATS);
      addRow("Sleep now", "", M_SLEEP);
      break;
    case L_LIBRARY:
      listTitle = "Library";
      if (lib.empty()) addRow("No books yet - use Wi-Fi upload", "", 0, C_DIM);
      for (size_t i = 0; i < lib.size(); i++)
        addRow(lib[i].title, String(pctOf(lib[i].pos, lib[i].words)) + "%", (int)i + 1, (book.loaded && lib[i].id == book.id) ? C_ACC : C_FG);
      break;
    case L_CHAPTERS:
      listTitle = "Chapters";
      if (book.chapters.empty()) addRow("This book has no chapter list", "", 0, C_DIM);
      for (size_t i = 0; i < book.chapters.size(); i++) {
        String t = book.chapters[i].title.length() ? book.chapters[i].title : "Chapter " + String(i + 1);
        addRow(t, String(pctOf(book.chapters[i].word, book.wordCount)) + "%", (int)i + 1, (int)i == chapterAt(book.pos) ? C_ACC : C_FG);
      }
      break;
    case L_BOOKMARKS:
      listTitle = "Bookmarks";
      if (book.bookmarks.empty()) addRow("None yet: hold top button to add", "", 0, C_DIM);
      for (size_t i = 0; i < book.bookmarks.size(); i++)
        addRow(bookmarkLabel(book.bookmarks[i]), (int)i + 1 == pendingConfirm ? "Delete?" : "X", (int)i + 1, C_FG, C_RED);
      break;
    case L_SETTINGS:
      listTitle = "Settings";
      addRow("Speed  (- left / right +)", String(settings.wpm) + " wpm", S_WPM);
      addRow("Word size", SIZE_NAMES[settings.fontSize], S_SIZE);
      addRow("Auto-sleep", SLEEP_MIN[settings.sleepIdx] ? String(SLEEP_MIN[settings.sleepIdx]) + " min" : String("Never"), S_SLEEP);
      addRow("Brightness", String((settings.brightIdx + 1) * 25) + "%", S_BRIGHT);
      addRow("Flip screen", settings.flip ? "On" : "Off", S_FLIP);
      addRow("Swap buttons", settings.swapButtons ? "On" : "Off", S_SWAP);
      addRow("Wi-Fi network", settings.wifiSsid.length() ? settings.wifiSsid : String("hotspot only"), S_WIFI);
      if (settings.wifiSsid.length()) addRow(pendingConfirm == S_FORGET ? "Tap again to forget Wi-Fi" : "Forget Wi-Fi", "", S_FORGET, pendingConfirm == S_FORGET ? C_RED : C_FG);
      addRow("Touch test", "", S_TOUCH);
      addRow("About", "v" FW_VERSION, S_ABOUT);
      break;
    case L_STATS: {
      listTitle = "Stats";
      addRow("Words read", String((unsigned long)settings.statWords), T_WORDS);
      uint32_t mins = (uint32_t)(settings.statMs / 60000ULL);
      addRow("Reading time", fmtDuration(mins), T_TIME);
      uint32_t avg = settings.statMs > 5000 ? (uint32_t)(settings.statWords * 60000ULL / settings.statMs) : 0;
      snprintf(b, sizeof b, "%lu wpm", (unsigned long)avg);
      addRow("Average speed", b, T_AVG);
      addRow("This session", String(sessionWords) + " words", T_SESSION);
      if (book.loaded) addRow("This book", String(pctOf(book.pos, book.wordCount)) + "%, " + fmtDuration(minutesLeft()) + " left", T_BOOK);
      addRow(pendingConfirm == T_RESET ? "Tap again to reset stats" : "Reset stats", "", T_RESET, pendingConfirm == T_RESET ? C_RED : C_FG);
      break;
    }
  }
  if (sel >= (int)rows.size()) sel = max(0, (int)rows.size() - 1);
}

static void ensureSelVisible() {
  if (sel < topRow) topRow = sel;
  if (sel >= topRow + VISIBLE_ROWS) topRow = sel - VISIBLE_ROWS + 1;
  topRow = constrain(topRow, 0, max(0, (int)rows.size() - VISIBLE_ROWS));
}

static void openList(ListKind k) {
  listKind = k;
  sel = 0; topRow = 0; pendingConfirm = -1;
  if (k == L_LIBRARY || k == L_MAIN) lib = listBooks();
  buildList();
  if (k == L_CHAPTERS && book.loaded) sel = max(0, chapterAt(book.pos));
  if (k == L_LIBRARY && book.loaded)
    for (size_t i = 0; i < lib.size(); i++) if (lib[i].id == book.id) sel = i;
  ensureSelVisible();
  screen = SCR_LIST;
  dirty = true;
}

static void goReader() { screen = SCR_READER; dirty = true; }

static void renderList() {
  canvas.fillScreen(C_BG);
  if (listKind != L_MAIN) drawButton(2, 2, 52, 22, "< Back", C_BTN);
  canvas.setFont(F_TEXT);
  canvas.setTextColor(C_ACC);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.drawString(listTitle, SCREEN_W / 2, 13);
  drawBattery(SCREEN_W - 4, 7);
  for (int v = 0; v < VISIBLE_ROWS; v++) {
    int i = topRow + v;
    if (i >= (int)rows.size()) break;
    int y = HEADER_H + 2 + v * ROW_H;
    if (i == sel) canvas.fillRect(0, y, SCREEN_W, ROW_H - 2, C_SEL);
    else canvas.drawFastHLine(8, y + ROW_H - 2, SCREEN_W - 16, C_DARK);
    canvas.setFont(F_SMALL);
    int rw = rows[i].r.length() ? canvas.textWidth(rows[i].r) + 14 : 0;
    canvas.setTextDatum(textdatum_t::middle_right);
    canvas.setTextColor(rows[i].rc);
    if (rw) canvas.drawString(rows[i].r, SCREEN_W - 10, y + ROW_H / 2 - 1);
    canvas.setFont(F_TEXT);
    canvas.setTextDatum(textdatum_t::middle_left);
    canvas.setTextColor(rows[i].lc);
    canvas.drawString(fitText(rows[i].l, SCREEN_W - 20 - rw), 8, y + ROW_H / 2 - 1);
  }
  if ((int)rows.size() > VISIBLE_ROWS) {  // scroll bar
    int h = SCREEN_H - HEADER_H - 4;
    int th = max(10, h * VISIBLE_ROWS / (int)rows.size());
    int ty = HEADER_H + 2 + (h - th) * topRow / max(1, (int)rows.size() - VISIBLE_ROWS);
    canvas.fillRect(SCREEN_W - 3, ty, 3, th, C_DIM);
  }
  drawToast();
}

static void enterWifi();
static void enterSleep();
static void enterTouchTest() { screen = SCR_TOUCHTEST; lastTX = lastTY = -1; dirty = true; }

static void listBack() {
  if (listKind == L_MAIN) return;  // the menu is home; don't drop back into the book
  openList(L_MAIN);
}

// x = touch x, or -1 for a button press
static void listActivate(int idx, int x) {
  if (idx < 0 || idx >= (int)rows.size()) return;
  int id = rows[idx].id;
  sel = idx;
  if (id == 0) { dirty = true; return; }
  switch (listKind) {
    case L_MAIN:
      if (id != M_SLEEP) pendingConfirm = -1;
      switch (id) {
        case M_CONT: goReader(); break;
        case M_LIB: openList(L_LIBRARY); break;
        case M_CHAP: openList(L_CHAPTERS); break;
        case M_BM: openList(L_BOOKMARKS); break;
        case M_WIFI: enterWifi(); break;
        case M_SET: openList(L_SETTINGS); break;
        case M_STATS: openList(L_STATS); break;
        case M_SLEEP:
          if (pendingConfirm == M_SLEEP) { pendingConfirm = -1; enterSleep(); }
          else { pendingConfirm = M_SLEEP; toast("Tap Sleep now again to sleep", 2500); }
          break;
      }
      return;
    case L_LIBRARY: {
      const BookInfo& bi = lib[id - 1];
      if (book.loaded && bi.id == book.id) { goReader(); return; }
      if (book.loaded) saveBookState();
      canvas.fillScreen(C_BG);
      canvas.setFont(F_TEXT);
      canvas.setTextColor(C_FG);
      canvas.setTextDatum(textdatum_t::middle_center);
      canvas.drawString("Opening...", SCREEN_W / 2, SCREEN_H / 2);
      canvas.pushSprite(0, 0);
      if (openBook(bi.id)) goReader();
      else { toast("Could not open book"); lib = listBooks(); buildList(); }
      return;
    }
    case L_CHAPTERS:
      jumpTo(book.chapters[id - 1].word);
      saveBookState();
      goReader();
      return;
    case L_BOOKMARKS: {
      bool del = (x >= SCREEN_W - 60);
      if (del) {
        if (pendingConfirm == id) {
          book.bookmarks.erase(book.bookmarks.begin() + (id - 1));
          saveBookState();
          pendingConfirm = -1;
          toast("Bookmark deleted");
        } else pendingConfirm = id;
        buildList();
        ensureSelVisible();
        dirty = true;
        return;
      }
      jumpTo(book.bookmarks[id - 1]);
      saveBookState();
      goReader();
      return;
    }
    case L_SETTINGS: {
      int prevConfirm = pendingConfirm;
      pendingConfirm = -1;
      switch (id) {
        case S_WPM:
          if (x >= 0 && x < SCREEN_W / 2) changeWpm(-WPM_STEP);
          else if (x >= 0) changeWpm(WPM_STEP);
          else settings.wpm = settings.wpm + WPM_STEP > WPM_MAX ? WPM_MIN : settings.wpm + WPM_STEP;
          wpmUntil = 0;
          break;
        case S_SIZE: settings.fontSize = (settings.fontSize + 1) % 3; break;
        case S_SLEEP: settings.sleepIdx = (settings.sleepIdx + 1) % 6; break;
        case S_BRIGHT: settings.brightIdx = (settings.brightIdx + 1) % 4; applyDisplaySettings(); break;
        case S_FLIP: settings.flip = !settings.flip; applyDisplaySettings(); break;
        case S_SWAP: settings.swapButtons = !settings.swapButtons; break;
        case S_WIFI: toast("Set Wi-Fi on the upload page", 2000); break;
        case S_FORGET:
          if (prevConfirm == S_FORGET) { settings.wifiSsid = ""; settings.wifiPass = ""; toast("Wi-Fi forgotten"); }
          else pendingConfirm = S_FORGET;
          break;
        case S_TOUCH: enterTouchTest(); return;
        case S_ABOUT: toast("RSVP Reader v" FW_VERSION, 2000); break;
      }
      saveSettings();
      buildList();
      dirty = true;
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
        dirty = true;
      }
      return;
  }
}

static void listEvent(const Event& e) {
  int n = rows.size();
  switch (e.t) {
    case EV_B_SHORT:
      if (n) { sel = (sel + 1) % n; ensureSelVisible(); dirty = true; }
      break;
    case EV_A_SHORT: listActivate(sel, -1); break;
    case EV_A_LONG: listBack(); break;
    case EV_B_LONG:  // context action: delete selected bookmark (press twice)
      if (listKind == L_BOOKMARKS) listActivate(sel, SCREEN_W - 1);
      break;
    case EV_TAP:
    case EV_HOLD:
      // Any touch on the top bar goes back. The drawn "< Back" button is small
      // and sits at the left edge, and a mirrored touch X would otherwise miss it.
      if (e.y < HEADER_H) { listBack(); break; }
      if (e.t == EV_HOLD) break;
      listActivate(topRow + (e.y - HEADER_H - 2) / ROW_H, e.x);
      break;
    case EV_SW_UP:
    case EV_SW_DOWN: {
      int step = max(1, e.d / ROW_H);
      topRow += (e.t == EV_SW_UP) ? step : -step;
      topRow = constrain(topRow, 0, max(0, n - VISIBLE_ROWS));
      sel = constrain(sel, topRow, min(n - 1, topRow + VISIBLE_ROWS - 1));
      dirty = true;
      break;
    }
    case EV_SW_RIGHT: listBack(); break;
    default: break;
  }
}

// ---------------------------------------------------------------------------
// Reader events
// ---------------------------------------------------------------------------
static void readerEvent(const Event& e) {
  if (!book.loaded) { openList(L_MAIN); return; }
  switch (e.t) {
    case EV_A_SHORT: if (playing) stopPlay(); else startPlay(); break;
    case EV_A_LONG: addBookmark(); break;
    case EV_B_SHORT: rewindSentence(); break;
    case EV_B_LONG: stopPlay(); openList(L_MAIN); break;
    case EV_TAP:
      // A tap must not pause reading. Stray touch reports were stopping playback,
      // and a tap while paused no longer resumes it. Use the KEY button to pause.
      if (playing) break;
      // While paused, a tap stays paused. Tapping the top bar opens the menu,
      // except the + Bookmark button on the right.
      if (e.y < 30) {
        if (e.x >= SCREEN_W - 120 && e.x < SCREEN_W - 36) addBookmark();
        else openList(L_MAIN);
      }
      break;
    case EV_HOLD: addBookmark(); break;
    case EV_SW_UP: changeWpm(WPM_STEP); break;
    case EV_SW_DOWN: changeWpm(-WPM_STEP); break;
    case EV_SW_LEFT: rewindSentence(); break;
    case EV_SW_RIGHT: forwardSentence(); break;
    default: break;
  }
}

// ---------------------------------------------------------------------------
// Wi-Fi upload screen
// ---------------------------------------------------------------------------
static void renderWifiStatus(const char* status) {
  canvas.fillScreen(C_BG);
  canvas.setTextDatum(textdatum_t::top_center);
  canvas.setFont(F_TEXT);
  canvas.setTextColor(C_ACC);
  canvas.drawString("Wi-Fi upload", SCREEN_W / 2, 6);
  if (status) {
    canvas.setTextColor(C_FG);
    canvas.drawString(status, SCREEN_W / 2, 70);
  } else {
    canvas.setFont(F_SMALL);
    canvas.setTextColor(C_FG);
    if (webIsAP()) canvas.drawString("1. On your phone, join Wi-Fi \"" AP_SSID "\"", SCREEN_W / 2, 34);
    else canvas.drawString("Connected to " + settings.wifiSsid + ". On the same network:", SCREEN_W / 2, 34);
    canvas.drawString(webIsAP() ? "2. Open this address in the browser:" : "open this address in the browser:", SCREEN_W / 2, 52);
    canvas.setFont(F_BIG);
    canvas.setTextColor(C_ACC);
    canvas.drawString("http://" + webIP(), SCREEN_W / 2, 72);
    canvas.setFont(F_SMALL);
    canvas.setTextColor(C_DIM);
    canvas.drawString("(or http://" MDNS_NAME ".local)", SCREEN_W / 2, 102);
    if (webLastEvent().length()) {
      canvas.setTextColor(C_GREEN);
      canvas.drawString(fitText(webLastEvent(), SCREEN_W - 10), SCREEN_W / 2, 122);
    }
    canvas.setTextColor(C_DIM);
    canvas.drawString("Hold a button when done", SCREEN_W / 2, 150);
    if (webIsAP()) {
      char d[96];
      snprintf(d, sizeof d, "on %lus  phones %d  joined %lu  left %lu  reason %d",
               (unsigned long)webApAgeSec(), webStaCount(),
               (unsigned long)webStaJoins(), (unsigned long)webStaLeaves(),
               webLastLeaveReason());
      canvas.drawString(d, SCREEN_W / 2, 132);
    }
  }
  canvas.pushSprite(0, 0);
}

static void enterWifi() {
  stopPlay();
  wifiReopen = book.loaded ? book.id : "";
  if (book.loaded) saveBookState();
  closeBook();  // frees PSRAM; reopened afterwards so a re-uploaded book is picked up
  screen = SCR_WIFI;
  String s = settings.wifiSsid.length() ? "Joining " + settings.wifiSsid + "..." : String("Starting hotspot...");
  renderWifiStatus(s.c_str());
  webStart();
  lastWebEv = webEventCount();
  dirty = true;
}

static void exitWifi() {
  renderWifiStatus("Stopping Wi-Fi...");
  webStop();
  if (wifiReopen.length() && bookExists(wifiReopen)) openBook(wifiReopen);
  else if (settings.lastBook.length() && bookExists(settings.lastBook)) openBook(settings.lastBook);
  openList(L_LIBRARY);
}

// ---------------------------------------------------------------------------
// Touch test (helps check the touch mapping on real hardware)
// ---------------------------------------------------------------------------
static void renderTouchTest() {
  canvas.fillScreen(C_BG);
  canvas.setFont(F_SMALL);
  canvas.setTextDatum(textdatum_t::top_left);
  canvas.setTextColor(C_ACC);
  canvas.drawString("Touch test - press a button to exit", 6, 4);
  canvas.setTextColor(C_FG);
  char b[64];
  snprintf(b, sizeof b, "chip 0x%02X  raw %d,%d  screen %d,%d", touchAddr(), lastRawX, lastRawY, lastTX, lastTY);
  canvas.drawString(touchOK ? b : "No touch controller found", 6, 22);
  canvas.drawRect(0, 0, SCREEN_W, SCREEN_H, C_DARK);
  if (lastTX >= 0) {
    canvas.drawFastHLine(lastTX - 12, lastTY, 25, C_RED);
    canvas.drawFastVLine(lastTX, lastTY - 12, 25, C_RED);
    canvas.drawCircle(lastTX, lastTY, 8, C_RED);
  }
}

// ---------------------------------------------------------------------------
// Sleep
// ---------------------------------------------------------------------------
static void enterSleep() {
  stopPlay();
  saveBookState();
  saveSettings();
  saveStats();
  canvas.fillScreen(C_BG);
  canvas.setTextDatum(textdatum_t::middle_center);
  canvas.setFont(F_TEXT);
  canvas.setTextColor(C_FG);
  canvas.drawString("Sleeping", SCREEN_W / 2, 70);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.drawString("Press the KEY button (IO14) to wake", SCREEN_W / 2, 100);
  canvas.pushSprite(0, 0);
  delay(1200);
  while (digitalRead(PIN_BUTTON_2) == LOW) delay(10);  // don't wake straight away
  touchSleep();
  tft.setBrightness(0);
  tft.sleep();
  digitalWrite(PIN_POWER_ON, LOW);
  rtc_gpio_pullup_en((gpio_num_t)PIN_BUTTON_2);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BUTTON_2);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BUTTON_2, 0);  // same wake source as LilyGO's Sleep example
  esp_deep_sleep_start();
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
  canvas.setTextColor(C_ACC);
  canvas.drawString("RSVP Reader", SCREEN_W / 2, SCREEN_H / 2 - 10);
  canvas.setFont(F_SMALL);
  canvas.setTextColor(C_DIM);
  canvas.drawString("v" FW_VERSION, SCREEN_W / 2, SCREEN_H / 2 + 20);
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
      case SCR_TOUCHTEST:
        if (e.t == EV_A_SHORT || e.t == EV_B_SHORT || e.t == EV_A_LONG || e.t == EV_B_LONG) openList(L_SETTINGS);
        else dirty = true;
        break;
    }
  }
  if (screen == SCR_TOUCHTEST && tDown) dirty = true;

  if (screen == SCR_WIFI) {
    webLoop();
    if (webEventCount() != lastWebEv) { lastWebEv = webEventCount(); dirty = true; }
    static uint32_t wifiUi = 0;
    static int wifiSta = -1;
    static uint32_t wifiJoins = 0, wifiLeaves = 0;
    if (millis() - wifiUi > 1000 || webStaCount() != wifiSta || webStaJoins() != wifiJoins || webStaLeaves() != wifiLeaves) {
      wifiUi = millis();
      wifiSta = webStaCount();
      wifiJoins = webStaJoins();
      wifiLeaves = webStaLeaves();
      dirty = true;
    }
    lastInput = millis();  // never auto-sleep during uploads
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
  if (playing) lastInput = now;

  if (toastUntil && now > toastUntil) { toastUntil = 0; dirty = true; }
  if (wpmUntil && now > wpmUntil) { wpmUntil = 0; dirty = true; }
  uint32_t prevMv = batMv;
  readBattery();
  if (batMv != prevMv && !playing) dirty = true;

  if (dirty) {
    dirty = false;
    switch (screen) {
      case SCR_READER: renderReader(); break;
      case SCR_LIST: renderList(); break;
      case SCR_WIFI: renderWifiStatus(nullptr); break;
      case SCR_TOUCHTEST: renderTouchTest(); break;
    }
    if (screen != SCR_WIFI) canvas.pushSprite(0, 0);
  }

  uint16_t sm = SLEEP_MIN[settings.sleepIdx];
  if (sm && !playing && screen != SCR_WIFI && now - lastInput > (uint32_t)sm * 60000UL) enterSleep();

  delay(playing ? 1 : 5);
}
