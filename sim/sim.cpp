// PC simulator for the reader. It compiles the real src/main.cpp, gesture.cpp
// and storage.cpp against the stubs in sim/stubs, drives them with scripted
// button and touch input on a simulated clock, checks behaviour, and saves a
// PNG of each screen (see sim/run.sh).
#include <sys/stat.h>
#include <algorithm>
#include <cstdarg>
#include <fstream>
#include <functional>
#include <vector>
#include "LittleFS.h"
#include "esp_sleep.h"
#include "Preferences.h"
#include "app.h"
#include "appass.h"
#include "paginate.h"
#include "lgfx_tdisplay.h"

extern LGFX tft;
void setup();
void loop();
int simScreen();
bool simPlaying();
const char* simListTitle();
int simRowCount();
int simRowTop(const char* prefix);
const char* simSelLabel();
int simMaxScroll();
bool simPage();
int simPageIndex();
int simPageCount();
uint32_t simPageFirst();
uint32_t simSecStart();
uint32_t simSecEnd();
bool simPageMarked();
bool simPageInfo();
bool simUsb();
bool simKeyIsTop();
bool simPlayIsTop();
const char* simToast();
int simPageHeadWords();

// --- simulated hardware ------------------------------------------------------
static uint32_t simMs = 5000;
static bool btnDown[2] = {false, false};  // [0] KEY/top, [1] BOOT/bottom
static TouchKind fingerKind = TOUCH_NONE;
static int16_t fingerRawX = 0, fingerRawY = 0;
static uint32_t simBatMv = 3900;
static bool simStaMode = false;
static bool webUp = false, simJoinFailed = false;
static int simPhones = 0;
static String simWebEvent;
struct SimSleep { std::string why; };
struct SimHang {};
static uint32_t simDeadline = 0;  // a test that sets this fails, instead of hanging, if the clock passes it
static bool simLcdPower = false;  // PIN_POWER_ON
static int simExt0Level = -1;     // level the KEY wake was last armed for
static esp_sleep_wakeup_cause_t simWakeCause = ESP_SLEEP_WAKEUP_UNDEFINED;

SerialStub Serial;
LittleFSStub LittleFS;
std::string simFsRoot;
bool simRenameReplaces = true;

uint32_t millis() { return simMs; }
uint32_t micros() { return simMs * 1000; }
static uint32_t simCpuMhz = 240;
bool setCpuFrequencyMhz(uint32_t mhz) { simCpuMhz = mhz; return true; }
void delay(uint32_t ms) {
  simMs += ms;
  if (simDeadline && (int32_t)(simMs - simDeadline) > 0) { simDeadline = 0; throw SimHang{}; }
}
void pinMode(int, int) {}
void digitalWrite(int pin, int v) { if (pin == PIN_POWER_ON) simLcdPower = v == HIGH; }
int digitalRead(int pin) { return (pin == PIN_BUTTON_2 && btnDown[0]) || (pin == PIN_BUTTON_1 && btnDown[1]) ? LOW : HIGH; }
void analogReadResolution(int) {}
void analogSetPinAttenuation(int, int) {}
uint32_t analogReadMilliVolts(int) { return simBatMv / 2; }
void esp_sleep_enable_ext0_wakeup(gpio_num_t, int level) { simExt0Level = level; }
esp_sleep_wakeup_cause_t esp_sleep_get_wakeup_cause() { return simWakeCause; }
void esp_deep_sleep_start() { throw SimSleep{}; }
size_t LittleFSStub::usedBytes() { return 3 * 1048576 + 400000; }

// touch.cpp
bool touchBegin() { return true; }
// A real I2C read takes a good fraction of a millisecond, so the clock moves
// between the top of loop() and the handling of the event it produces. The
// auto-sleep bug in 1.0.0 depended on exactly that.
TouchKind touchRead(int16_t& x, int16_t& y) { simMs += 1; x = fingerRawX; y = fingerRawY; return fingerKind; }
void touchSleep() {}
uint8_t touchAddr() { return 0x15; }
String touchInfo() { return "CST816T fw 2"; }

// web.cpp
static uint32_t simRnd() { static uint32_t s = 20241; s = s * 1664525u + 1013904223u; return s >> 4; }
bool webStart() {
  webUp = true;
  if (!apPassValid(settings.apPass.c_str())) { char p[AP_PASS_LEN + 1]; apPassMake(p, simRnd); settings.apPass = p; }  // as web.cpp does
  return simStaMode;
}
void webStop() { webUp = false; }
void webLoop() {}
String webIP() { return simStaMode ? "192.168.1.57" : "192.168.4.1"; }
bool webIsAP() { return !simStaMode; }
bool webJoinFailed() { return simJoinFailed; }
uint32_t webEventCount() { return 0; }
String webLastEvent() { return simWebEvent; }
int webStaCount() { return simPhones; }
static uint32_t simWebIdle = 0;
uint32_t webIdleMs() { return simWebIdle; }

// --- script helpers ----------------------------------------------------------
static const int HEADER_ROWS_Y = 26, ROW_PX = 48;  // list geometry in main.cpp
static std::string outDir;
static int failures = 0, checks = 0;

static void run(uint32_t ms) { for (uint32_t end = simMs + ms; (int32_t)(end - simMs) > 0;) loop(); }
// A finger at screen (sx, sy): the raw panel coordinates that main.cpp's
// mapTouch() turns back into that point, whatever the orientation in config.h.
static void finger(int sx, int sy) {
  if (TOUCH_INVERT_X) sx = SCREEN_W - 1 - sx;
  if (TOUCH_INVERT_Y) sy = SCREEN_H - 1 - sy;
  fingerKind = TOUCH_POINT;
  fingerRawX = TOUCH_SWAP_XY ? sy : sx;
  fingerRawY = TOUCH_SWAP_XY ? sx : sy;
}
static void homeKey() { fingerKind = TOUCH_HOME; fingerRawX = 85; fingerRawY = 360; }
static void lift() { fingerKind = TOUCH_NONE; run(150); }
static void settle() { run(INPUT_LOCK_MS + 100); }  // wait out the lock that follows a screen change
static void tap(int x, int y, int ms = 110) { finger(x, y); run(ms); lift(); settle(); }
static void drag(int x0, int y0, int x1, int y1, int ms = 300, bool release = true) {
  int steps = ms / 12;
  for (int i = 0; i <= steps; i++) { finger(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps); run(12); }
  if (release) { lift(); settle(); }
}
static void press(int b, int ms = 120) { btnDown[b] = true; run(ms); btnDown[b] = false; run(120); settle(); }
static void tapHome(int ms = 120) { homeKey(); run(ms); lift(); settle(); }
enum { A = 0, B = 1 };
enum { READER = 0, LIST = 1, WIFI = 2 };
static bool onList(const char* title) { return simScreen() == LIST && !strcmp(simListTitle(), title); }

// Scroll a row into view with real drags. Returns its top edge, or -10000.
static int showRow(const char* label) {
  for (int i = 0; i < 30; i++) {
    int top = simRowTop(label);
    if (top == -10000) return top;
    if (top < HEADER_ROWS_Y) drag(200, 60, 200, 60 + min(100, HEADER_ROWS_Y - top + 6), 200);
    else if (top + ROW_PX > SCREEN_H) drag(200, 150, 200, 150 - min(100, top + ROW_PX - SCREEN_H + 6), 200);
    else return top;
  }
  return -10000;
}
// ...then tap it at x.
static bool tapRow(const char* label, int x = 160) {
  int top = showRow(label);
  if (top == -10000) return false;
  tap(x, top + ROW_PX / 2);
  return true;
}
static void toMenu() {  // from anywhere in the menus
  for (int i = 0; i < 4 && !onList("Menu"); i++) {
    if (simScreen() == READER) { if (simPlaying()) press(A); press(B, 800); }
    else tapHome();
  }
}

static void shot(const char* name, bool settleFirst = true) {
  if (settleFirst) run(30);
  std::string path = outDir + "/" + name + ".ppm";
  FILE* f = fopen(path.c_str(), "wb");
  fprintf(f, "P6\n%d %d\n255\n", SCREEN_W, SCREEN_H);
  for (int y = 0; y < SCREEN_H; y++)
    for (int x = 0; x < SCREEN_W; x++) {
      uint16_t c = tft.readPixel(x, y);
      uint8_t rgb[3] = {(uint8_t)(((c >> 11) & 31) * 255 / 31), (uint8_t)(((c >> 5) & 63) * 255 / 63), (uint8_t)((c & 31) * 255 / 31)};
      fwrite(rgb, 1, 3, f);
    }
  fclose(f);
}

static void check(bool ok, const char* fmt, ...) {
  char b[200];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(b, sizeof b, fmt, ap);
  va_end(ap);
  checks++;
  if (!ok) failures++;
  printf("  %s  %s\n", ok ? "ok  " : "FAIL", b);
}

// Text shown on screen is not readable from here, so checks look at state the
// firmware exposes (book position, bookmarks, settings) and at storage.
static bool exists(const char* p) { return LittleFS.exists(p); }
static void writeFile(const char* p, const std::string& s) { std::ofstream(simFsRoot + p, std::ios::binary) << s; }
static std::string readFile(const char* p) { std::ifstream f(simFsRoot + p, std::ios::binary); return std::string(std::istreambuf_iterator<char>(f), {}); }

static const char* PARA[] = {
    "The lamp on the workbench had been burning since before dawn, and the room smelled of solder and cold coffee.",
    "Marta turned the little board over in her fingers. \"It reads one word at a time,\" she said, \"and somehow that is enough.\"",
    "Outside, the first tram of the morning rattled past; nobody inside the workshop looked up.",
    "He had expected disappointment. Instead there was a quiet, unreasonable satisfaction in watching the words arrive, each exactly where the last had been.",
    "\"Try it faster,\" Dr. Okafor suggested. She adjusted the dial, and the sentences began to run together like water over stones.",
    "Counterrevolutionaries, institutionalization, uncharacteristically: the long words were the real test of the thing.",
};

// headings: each chapter opens with its title as a paragraph of its own, as most EPUBs do.
static void makeBook(const char* id, const char* title, const char* author, int chapters, int parasPerChapter, bool headings = false) {
  std::string text, meta = std::string("{\"title\":\"") + title + "\",\"author\":\"" + author + "\",\"chapters\":[";
  int words = 0;
  static const char* NAMES[] = {"The Workshop", "A Word at a Time", "Morning Trams", "The Dial", "Water Over Stones", "An Unreasonable Satisfaction", "What the Long Words Were For"};
  for (int c = 0; c < chapters; c++) {
    meta += std::string(c ? "," : "") + "[\"" + std::to_string(c + 1) + ". " + NAMES[c % 7] + "\"," + std::to_string(words) + "]";
    if (headings) {
      std::string h = std::to_string(c + 1) + ". " + NAMES[c % 7];
      text += h + "\n";
      words += 1 + (int)std::count(h.begin(), h.end(), ' ');
    }
    for (int p = 0; p < parasPerChapter; p++) {
      const char* s = PARA[(c + p) % 6];
      text += std::string(s) + "\n";
      for (const char* q = s; *q; q++) if (*q == ' ') words++;
      words++;
    }
  }
  meta += "],\"words\":" + std::to_string(words) + "}";
  writeFile((std::string("/b/") + id + ".txt").c_str(), text);
  writeFile((std::string("/b/") + id + ".json").c_str(), meta);
}

static void seekWord(const char* prefix) {
  char w[64];
  for (uint32_t i = 0; i < book.wordCount; i++) { wordText(i, w, sizeof w); if (!strncmp(w, prefix, strlen(prefix))) { book.pos = i; return; } }
}

static int scenarioEmpty() {
  setup();
  settle();
  shot("50_menu_no_books");
  tapRow("Library");
  shot("51_library_empty");
  return 0;
}

int main(int argc, char** argv) {
  outDir = argc > 1 ? argv[1] : "out";
  simFsRoot = outDir + "/fs";
  mkdir(outDir.c_str(), 0755);
  mkdir(simFsRoot.c_str(), 0755);
  Preferences::store()["sleepv3"] = "1";
  Preferences::store()["sleep"] = "5";  // auto-sleep Never unless a test turns it on
  if (argc > 2 && !strcmp(argv[2], "empty")) return scenarioEmpty();
  mkdir((simFsRoot + "/b").c_str(), 0755);
  mkdir((simFsRoot + "/s").c_str(), 0755);

  makeBook("a1b2c3d4", "The Quiet Engine", "R. Halloran", 12, 40);
  makeBook("0badf00d", "A Field Guide to Reading Faster Than You Thought Possible", "Imogen Vasquez-Thornbury", 30, 12);
  makeBook("deadbeef", "Tram Lines", "", 3, 30);
  makeBook("10c0ffee", "Long Haul", "", 1, 1600, true);  // one chapter of about 30,000 words
  writeFile("/s/a1b2c3d4.json", "{\"pos\":2210,\"bm\":[120,1890]}");
  writeFile("/s/deadbeef.json", "{\"pos\":900,\"bm\":[]}");
  // Leftovers the start-up sweep must deal with:
  writeFile("/b/11111111.txt", "orphan text with no index");     // upload that lost its second half
  writeFile("/b/22222222.json", "{\"title\":\"x\"}");            // index with no text
  writeFile("/b/a1b2c3d4.txt.tmp", "partial");                   // interrupted upload
  writeFile("/b/a1b2c3d4.txt.new", "staged");                    // staged text never committed
  writeFile("/b/c0ffee00.json", "{\"title\":\"Zebra Crossing\",\"author\":\"\",\"words\":4,\"chapters\":[]}");
  writeFile("/b/c0ffee00.txt.new", "new text of this book");      // replacement cut off after the old text was removed
  writeFile("/b/feedf00d.txt", "text that is already in place");  // new book cut off between its two renames
  writeFile("/b/feedf00d.json.tmp", "{\"title\":\"Yonder\",\"author\":\"\",\"words\":6,\"chapters\":[]}");
  writeFile("/s/33333333.json", "{\"pos\":5}");                  // state of a deleted book
  writeFile("/s/0badf00d.json.tmp", "{\"pos\":777,\"bm\":[]}");  // save cut off after the old file was removed
  writeFile("/s/deadbeef.json.tmp", "{\"pos\":1,");              // save cut off mid-write, old file still there
  Preferences::store()["last"] = "a1b2c3d4";

  try {
    printf("Start-up sweep\n");
    setup();
    check(!exists("/b/11111111.txt") && !exists("/b/22222222.json"), "half-uploaded books are removed");
    check(!exists("/b/a1b2c3d4.txt.tmp") && !exists("/b/a1b2c3d4.txt.new"), "upload leftovers are removed");
    check(exists("/b/a1b2c3d4.txt") && exists("/b/a1b2c3d4.json") && exists("/b/0badf00d.txt") && exists("/b/deadbeef.json"), "complete books are kept");
    check(exists("/b/c0ffee00.txt") && !exists("/b/c0ffee00.txt.new") && exists("/b/c0ffee00.json"), "an interrupted book replacement is completed");
    check(exists("/b/feedf00d.json") && exists("/b/feedf00d.txt") && !exists("/b/feedf00d.json.tmp"), "an upload cut off between its two renames is completed");
    check(!exists("/s/33333333.json"), "state of a deleted book is removed");
    check(readFile("/s/0badf00d.json").find("777") != std::string::npos && !exists("/s/0badf00d.json.tmp"), "interrupted state save is completed");
    check(readFile("/s/deadbeef.json").find("900") != std::string::npos && !exists("/s/deadbeef.json.tmp"), "half-written state save is discarded, old state kept");
    check(book.loaded && book.pos == 2210 && book.bookmarks.size() == 2, "last book reopens at its saved position");
    settle();
    check(onList("Menu"), "starts on the menu");
    shot("01_menu");

    printf("Touch: stray contact\n");
    uint32_t pos0 = book.pos;
    finger(160, 100); run(13); lift(); settle();   // 13 ms graze on a row
    check(onList("Menu"), "a 13 ms graze on a row does nothing");
    homeKey(); run(13); lift(); settle();          // home key brushed
    homeKey(); run(900); lift(); settle();         // thumb resting on the home key
    tapRow("Library");
    homeKey(); run(13); lift(); settle();
    homeKey(); run(900); lift(); settle();
    check(onList("Library"), "a brush or a resting thumb on the home key does nothing");
    tapHome();
    check(onList("Menu"), "a tap on the home key goes back");

    printf("Touch: press feedback, scrolling, selection\n");
    finger(160, simRowTop("Library") + 24); run(80);
    shot("02_row_pressed");
    check(onList("Menu"), "a row does not fire while the finger is still down");
    lift(); settle();
    check(onList("Library"), "lifting without moving opens the row");
    shot("03_library");
    tapHome();
    drag(160, 150, 160, 40, 300, false);
    shot("04_menu_dragging");
    check(onList("Menu"), "dragging scrolls and opens nothing");
    lift(); settle();
    finger(160, 100); run(80); drag(160, 100, 160, 130, 150);  // press, then slide away
    check(onList("Menu"), "sliding off a pressed row cancels it");
    finger(160, 100); run(900); lift(); settle();               // press and hold
    check(onList("Menu"), "holding a row cancels it");

    tapRow("Chapters");
    check(onList("Chapters"), "Chapters opens");
    shot("05_chapters");
    drag(160, 120, 160, 95, 150);                  // 25 px: the old code treated this as a tap
    check(onList("Chapters") && book.pos == pos0, "a 25 px drag in Chapters scrolls and does not jump");
    tapRow("9. ");
    check(simScreen() == READER && book.pos != pos0 && book.prev == pos0, "tapping a chapter jumps and remembers the old spot (%u -> %u)", pos0, book.pos);
    shot("06_paused_chapter_start");
    tap(30, 12);                                   // Menu button
    check(onList("Menu") && simRowTop("Back to previous") != -10000, "Menu button opens the menu, which now offers the previous spot");
    shot("07_menu_previous_spot");
    tapRow("Back to previous");
    check(simScreen() == READER && book.pos == pos0, "Back to previous spot returns to %u", pos0);

    printf("Reader\n");
    shot("08_paused");
    finger(30, 12); run(80);
    shot("09_paused_menu_pressed");
    lift(); settle();
    press(A, 800);  // nothing to assert: hold top = bookmark, covered below
    run(1600);
    toMenu(); tapRow("Continue");
    size_t bm = book.bookmarks.size();
    tap(160, 100);
    check(simScreen() == READER && !simPlaying() && book.bookmarks.size() == bm, "a tap on the paused text does nothing");
    tap(240, 12);
    check(book.bookmarks.size() == bm + 1 || book.bookmarks.size() == bm, "+ Bookmark handled");
    shot("10_bookmark_toast");
    run(2000);
    uint16_t wpm0 = settings.wpm;
    drag(200, 130, 200, 60);
    check(settings.wpm == wpm0 + WPM_STEP, "swipe up while paused raises speed");
    shot("11_paused_speed_change");
    run(1500);
    pos0 = book.pos;
    drag(60, 90, 260, 90);
    check(book.pos > pos0, "swipe right while paused goes to the next sentence");
    tapHome();
    check(onList("Menu"), "home key while paused opens the menu");
    check(simCpuMhz == CPU_MHZ_FAST, "menus run at full CPU speed (%u MHz)", simCpuMhz);
    tapRow("Continue");
    press(A);
    check(simPlaying(), "the play button starts playing");
    check(simCpuMhz == CPU_MHZ_READING, "the reading screen runs slowed down (%u MHz)", simCpuMhz);
    run(700);
    shot("12_playing");
    bm = book.bookmarks.size();
    tap(160, 90);
    finger(160, 90); run(900); lift(); settle();   // hold
    drag(60, 90, 260, 90);                         // sideways swipe
    tapHome();
    check(simPlaying() && simScreen() == READER && book.bookmarks.size() == bm, "tap, hold, sideways swipe and home key are inert while playing");
    wpm0 = settings.wpm;
    drag(200, 130, 200, 50);
    check(settings.wpm == wpm0 + WPM_STEP, "swipe up while playing raises speed");
    shot("13_playing_speed_change");
    press(A);
    check(!simPlaying(), "the play button pauses");
    static const char* SIZE[] = {"small", "medium", "large"};
    for (int fs = 0; fs < 3; fs++) {               // each word size: a long word and an ordinary one
      settings.fontSize = fs;
      char name[40];
      seekWord("institutionalization"); press(A); run(20);
      snprintf(name, sizeof name, "14_long_word_%s", SIZE[fs]); shot(name);
      press(A);
      seekWord("satisfaction"); press(A); run(20);
      snprintf(name, sizeof name, "15_word_%s", SIZE[fs]); shot(name);
      press(A);
    }
    settings.fontSize = 1;
    book.pos = 2210;

    printf("Menus\n");
    toMenu();
    for (int i = 0; i < 3; i++) press(B);
    shot("16_menu_button_highlight");
    tapRow("Bookmarks");
    check(onList("Bookmarks"), "Bookmarks opens");
    shot("17_bookmarks");
    bm = book.bookmarks.size();
    tap(300, 26 + 24);
    shot("18_bookmark_delete_confirm");
    check(book.bookmarks.size() == bm, "X asks before deleting");
    tap(300, 26 + 24);
    check(book.bookmarks.size() == bm - 1, "Delete? removes the bookmark");
    run(1600);
    drag(60, 100, 200, 100);
    check(onList("Menu"), "swipe right goes back");
    tapRow("Settings");
    check(onList("Reader settings"), "Settings opens Reader settings");
    shot("19_reader_settings");
    wpm0 = settings.wpm;
    tap(280, simRowTop("Speed") + 24);
    check(settings.wpm == wpm0 + WPM_STEP, "Speed + raises speed");
    tap(40, simRowTop("Speed") + 24); tap(40, simRowTop("Speed") + 24);
    check(settings.wpm == wpm0 - WPM_STEP, "Speed - lowers speed");
    tap(160, simRowTop("Speed") + 24);
    check(settings.wpm == wpm0 - WPM_STEP, "the middle of the Speed row does nothing");
    // One touch must not act on two screens: tap Device settings, then touch
    // again at once on the same spot, where "Flip screen" will be.
    bool flip0 = settings.flip;
    int y = showRow("Device settings") + 24;
    finger(160, y); run(110); lift();
    finger(160, y); run(110); lift();
    check(onList("Device settings") && settings.flip == flip0, "a touch right after a screen change is ignored");
    settle();
    shot("20_device_settings");
    uint8_t br = settings.brightIdx;
    tapRow("Brightness");
    check(settings.brightIdx == (br + 1) % 4, "Brightness cycles");
    tapRow("Auto-sleep");
    check(settings.sleepIdx == 0, "Auto-sleep cycles from Never to 1 min");
    settings.sleepIdx = 5;
    settings.wifiSsid = "HomeNet-IoT";
    tapRow("Swap buttons"); tapRow("Swap buttons");
    shot("21_device_settings_bottom");
    tapRow("Forget Wi-Fi");
    shot("22_forget_confirm");
    check(settings.wifiSsid.length() > 0, "Forget Wi-Fi asks first");
    press(B);                                      // moving the highlight withdraws the confirmation
    tapRow("Forget Wi-Fi");
    check(settings.wifiSsid.length() > 0, "moving off the row withdraws the confirmation");
    tapRow("About");
    check(onList("About"), "About opens");
    shot("23_about");
    check(simMaxScroll() == 0 && simRowCount() == 7, "About fits on one screen (%d rows)", simRowCount());
    tap(30, 12);                                   // < Back
    check(onList("Device settings"), "< Back from About returns to Device settings");
    tapHome();
    check(onList("Reader settings"), "back from Device settings returns to Reader settings");
    toMenu();
    tapRow("Stats");
    shot("26_stats");
    press(B);
    check(simRowTop("Reset stats") >= 26 && simRowTop("Reset stats") + ROW_PX <= 170 && simSelLabel() == std::string("Reset stats"), "the back button skips the read-only Stats rows and lands on Reset stats");
    press(B);
    check(simRowTop("Words read") == 26, "pressing it again brings the top of Stats back");
    toMenu();
    tapRow("Library");
    tapRow("A Field Guide");
    check(simScreen() == READER && book.id == String("0badf00d") && book.pos == 777, "opening another book restores its own position");
    shot("27_paused_long_title");
    toMenu();
    shot("28_menu_long_title");
    tapRow("Library");
    shot("29_library_current_book");
    tapRow("The Quiet Engine");
    check(book.id == String("a1b2c3d4") && book.pos == 2210, "switching back keeps the first book's position");

    printf("Page mode\n");
    const char* STATE = "/s/a1b2c3d4.json";
    check(!simPage(), "a book starts in Word mode");
    shot("60_paused_page_button");
    tap(77, 12);                                   // Page button on the paused screen
    check(simScreen() == READER && simPage() && readFile(STATE).find("\"page\":true") != std::string::npos, "the Page button switches to Page mode and saves it");
    check(book.pos == 2210 && simPageMarked(), "the page opens at the word you were on, marked (page %d of %d)", simPageIndex() + 1, simPageCount());
    // The reader is held with the buttons on the left, where KEY, the play
    // button unless swapped, is the lower one. The hints used to call it "top".
    check(!strcmp(simToast(), "Hold the bottom button to read"), "the hint names the play button where it is: \"%s\"", simToast());
    {
      bool f0 = settings.flip, s0 = settings.swapButtons, ok = true;
      for (int i = 0; i < 4; i++) {
        settings.flip = i & 1; settings.swapButtons = i & 2;
        // KEY is on top only when the reader is turned round; play is KEY unless swapped
        bool keyTop = settings.flip, playTop = settings.swapButtons ? !keyTop : keyTop;
        ok = ok && simKeyIsTop() == keyTop && simPlayIsTop() == playTop;
      }
      settings.flip = f0; settings.swapButtons = s0;
      check(ok, "top and bottom in the hints follow Flip screen and Swap buttons");
    }
    shot("61_page_arrival_hint", false);
    run(2600);
    shot("62_page_marked");
    check(simCpuMhz == CPU_MHZ_READING, "Page mode runs at the reading clock speed (%u MHz)", simCpuMhz);
    int pg = simPageIndex();
    uint32_t first = simPageFirst();
    press(A);
    check(simPageIndex() == pg + 1 && book.pos == simPageFirst() && book.pos > 2210 && !simPageMarked(), "the play button turns to the next page and moves the place to its first word");
    shot("63_page_next");
    uint32_t second = book.pos;
    press(B);
    check(simPageIndex() == pg && book.pos == first, "the back button turns back to the page before");
    drag(260, 90, 60, 90);
    check(book.pos == second, "swipe left turns to the next page");
    drag(60, 90, 260, 90);
    check(book.pos == first, "swipe right turns back");
    tap(300, 90); tap(20, 90);
    check(book.pos == first && !simPageInfo(), "taps at the edges do not turn pages");
    tap(160, 90);
    check(simPageInfo() && book.pos == first, "a tap shows the chapter and page number");
    shot("64_page_details", false);
    run(PAGE_INFO_MS + 200);
    check(!simPageInfo(), "the details go away by themselves");
    bm = book.bookmarks.size();
    finger(160, 90); run(900); lift(); settle();
    check(book.bookmarks.size() == bm + 1 && book.bookmarks.end() != std::find(book.bookmarks.begin(), book.bookmarks.end(), first), "press and hold bookmarks the page");
    run(1600);
    shot("65_page_bookmarked");
    // Across a chapter boundary and back.
    uint32_t secStart = simSecStart(), secEnd = simSecEnd();
    for (int i = 0; i < 200 && book.pos < secEnd; i++) press(A);
    check(book.pos == secEnd && simPageIndex() == 0 && simSecStart() == secEnd, "the last page of a chapter turns to the first page of the next");
    shot("66_page_chapter_start");
    press(B);
    check(book.pos < secEnd && simSecStart() == secStart && simPageIndex() == simPageCount() - 1 && book.pos == simPageFirst(), "turning back from a chapter's first page shows the last page of the one before");
    shot("67_page_chapter_end");
    press(A);
    check(book.pos == secEnd, "and forward again returns to the chapter's first page");
    // Back to one word at a time, and back to the page.
    btnDown[A] = true; run(LONG_PRESS_MS + 40);
    check(simPlaying() && book.pos == secEnd, "holding the play button reads on from this page, one word at a time");
    btnDown[A] = false; run(3000);
    check(simPlaying() && book.pos > secEnd, "letting go of the button does not pause");
    press(A);
    check(!simPlaying() && simPage() && book.pos > secEnd && simPageMarked(), "pausing returns to the page, with the word you stopped on marked");
    shot("68_page_after_pause");
    uint32_t place = book.pos;
    int pagesLarge = simPageCount();
    toMenu();
    shot("69_menu_in_page_mode");
    tapRow("Settings"); tapRow("Page text");
    check(settings.pageSize == 0, "Page text switches to Small");
    shot("70_reader_settings_page_rows");
    toMenu(); tapRow("Continue");
    check(book.pos == place && simPageCount() < pagesLarge && simPageFirst() <= place, "a change of text size keeps the place (%d pages, was %d)", simPageCount(), pagesLarge);
    shot("71_page_small_text");
    toMenu(); tapRow("Settings"); tapRow("Page text");
    // Per book, and remembered.
    toMenu(); tapRow("Library"); tapRow("Tram Lines");
    check(simScreen() == READER && !simPage(), "Page mode is per book: another book opens in Word mode");
    toMenu(); tapRow("Library"); tapRow("The Quiet Engine");
    check(simPage() && book.pos == place, "and the first book comes back in Page mode at its place");
    // Ends of the book.
    book.pos = 0; press(B);
    check(book.pos == 0 && simPage(), "the first page does not turn back");
    run(1600);
    book.pos = book.wordCount - 1; press(A);
    check(book.pos == book.wordCount - 1, "the last page does not turn forward");
    shot("72_page_end_of_book", false);
    run(1600);
    press(A, 800);
    check(!simPlaying(), "holding to read on the last word does not start");
    run(1600);
    // The menu switches back; "When paused: Page" brings the page up on every pause.
    book.pos = place;
    toMenu(); tapRow("Read word by word");
    check(simScreen() == READER && !simPage() && readFile(STATE).find("page") == std::string::npos, "the menu switches back to Word mode and saves it");
    toMenu(); tapRow("Settings"); tapRow("When paused");
    check(settings.pausePage, "When paused switches to Page");
    toMenu(); tapRow("Continue");
    press(A); run(1500);
    check(simPlaying() && !simPage(), "the words run as usual");
    press(A);
    check(!simPlaying() && simPage() && simPageMarked(), "with When paused set to Page, pausing shows the page");
    toMenu(); tapRow("Settings"); tapRow("When paused");
    check(!settings.pausePage, "When paused switches back to Sentence");
    // A chapter too long to lay out in one go is cut into sections at a paragraph start.
    toMenu(); tapRow("Library"); tapRow("Long Haul");
    toMenu(); tapRow("Read as pages"); run(2600);
    check(simPageHeadWords() == 3, "a chapter's short first paragraph is drawn as its heading (%d words)", simPageHeadWords());
    shot("73_page_chapter_heading");
    check(simPage() && simSecStart() == 0 && simSecEnd() < book.wordCount, "a 30,000-word chapter is laid out in sections (first ends at word %u of %u)", simSecEnd(), book.wordCount);
    uint32_t cut = simSecEnd();
    check(cut >= PG_SECTION_WORDS && wordParaEnd(cut - 1), "the cut is at the start of a paragraph");
    book.pos = cut - 150;
    for (int i = 0; i < 20 && book.pos < cut; i++) press(A);
    check(book.pos == cut && simSecStart() == cut, "pages turn across the cut");
    press(B);
    check(book.pos < cut && simSecEnd() == cut && book.pos == simPageFirst() && simPageIndex() == simPageCount() - 1, "and back across it");
    press(A);
    check(book.pos == cut, "landing on the same page again");
    toMenu(); tapRow("Read word by word");
    toMenu(); tapRow("Library"); tapRow("The Quiet Engine");
    check(simScreen() == READER && simPage(), "the first book is still in Page mode");
    toMenu(); tapRow("Read word by word");
    book.pos = 2210;
    check(simScreen() == READER && !simPage(), "back in Word mode for the rest of the script");

    printf("Storage\n");
    simRenameReplaces = false;                     // a filesystem layer that will not rename over a file
    tap(240, 12);                                  // + Bookmark -> saves state
    check(readFile("/s/a1b2c3d4.json").find("2210") != std::string::npos && !exists("/s/a1b2c3d4.json.tmp"), "state still saves if rename will not replace a file");
    simRenameReplaces = true;
    run(2000);

    printf("Wi-Fi screen\n");
    toMenu();
    tapRow("Wi-Fi upload");
    check(simScreen() == WIFI && !book.loaded, "Wi-Fi upload opens and closes the book");
    run(50);
    check(simCpuMhz == CPU_MHZ_FAST, "Wi-Fi upload runs at full CPU speed");
    run(1200);
    shot("30_wifi_hotspot");
    simPhones = 1; run(1200);
    shot("31_wifi_hotspot_phone_connected");
    simWebEvent = "Received: Tram Lines"; run(1200);
    shot("32_wifi_hotspot_received");
    tap(160, 90); press(A); tapHome();
    check(simScreen() == WIFI, "taps and short presses do not close Wi-Fi");
    press(A, 800);
    check(onList("Library") && book.loaded, "holding a button leaves Wi-Fi and reopens the book");
    simStaMode = true; simPhones = 0; simWebEvent = "";
    toMenu(); tapRow("Wi-Fi upload"); run(1200);
    shot("33_wifi_home_network");
    press(B, 800);
    simStaMode = false; simJoinFailed = true;
    toMenu(); tapRow("Wi-Fi upload"); run(1200);
    shot("34_wifi_join_failed");
    simWebIdle = WIFI_IDLE_MS + 1; run(50); simWebIdle = 0;
    check(onList("Library") && !webUp, "Wi-Fi upload closes itself when the page has not been used for 10 minutes");
    shot("38_wifi_idle_closed");
    simJoinFailed = false;
    toMenu(); tapRow("Wi-Fi upload"); run(1200);
    simBatMv = 3100;
    bool sleptWifi = false;
    try { run(40000); } catch (SimSleep&) { sleptWifi = true; }
    check(sleptWifi && !webUp, "low battery sleeps in Wi-Fi mode too, and stops the server first");
    simBatMv = 3900;                               // "charged": let the next readings clear the low state
    for (int i = 0; i < 20; i++) { try { run(1000); } catch (SimSleep&) {} }
    if (simScreen() == WIFI) press(B, 800);

    // The board can't tell the processor it is charging; the battery pin just
    // reads the USB rail (about 5 V) while a cable is in.
    printf("Charging\n");
    toMenu();
    run(BAT_READ_MS + 100);
    check(!simUsb() && !*simToast(), "on battery: the level icon, no message");
    // Runs until the next battery reading changes the USB state (one reading period at most).
    auto untilUsb = [&](bool want) { for (int i = 0; i <= BAT_READ_MS / 100 && simUsb() != want; i++) run(100); };
    simBatMv = 4950;
    untilUsb(true);
    check(simUsb() && !strcmp(simToast(), "Charging"), "a USB cable is noticed within %d s and says so (\"%s\")", BAT_READ_MS / 1000, simToast());
    shot("80_charging_message", false);
    run(2500);
    check(simUsb() && !*simToast(), "the message clears and the charging icon stays");
    shot("81_menu_charging");
    tapRow("Continue");
    shot("82_paused_charging");
    tap(77, 12);                                   // Page mode, for its details bar
    run(2600);
    tap(160, 80);
    shot("83_page_details_charging");
    run(PAGE_INFO_MS + 200);
    toMenu(); tapRow("Read word by word");
    press(A); run(400);
    shot("84_playing_charging", false);
    press(A);
    bool sleptUsb = false;
    try { run(40000); } catch (SimSleep&) { sleptUsb = true; }
    check(!sleptUsb && !*simToast(), "USB power is steady: no repeated messages, no low-battery sleep");
    simBatMv = 4350;                               // a weak supply sagging towards the threshold
    run(BAT_READ_MS + 100);
    check(simUsb() && !*simToast(), "a sagging USB supply still counts as USB");
    simBatMv = 4100;
    untilUsb(false);
    check(!simUsb() && !strcmp(simToast(), "On battery, 92%"), "unplugging shows the level again (\"%s\")", simToast());
    shot("85_unplugged_message", false);
    run(2500);
    simBatMv = 3900;
    run(BAT_READ_MS + 100);
    check(!simUsb() && !*simToast(), "a change of level alone shows no message");

    printf("Sleep\n");
    toMenu();
    tapRow("Sleep now");
    shot("35_sleep_confirm");
    check(onList("Menu"), "Sleep now asks first");
    press(B); press(B);                            // move away: withdrawn
    settings.sleepIdx = 0;                         // 1 minute
    bool sleptInUse = false;
    try { for (int i = 0; i < 40; i++) { tap(160, 12); run(5000); } }  // 3+ minutes of use, an input every 5 s
    catch (SimSleep&) { sleptInUse = true; }
    check(!sleptInUse, "no sleep while in use (the 1.0.0 bug slept on input)");
    if (sleptInUse) settings.sleepIdx = 5;
    bool slept = false;
    try { run(70000); } catch (SimSleep&) { slept = true; }
    check(slept, "sleeps after one idle minute");
    check(simExt0Level == 0 && !simLcdPower && tft.brightness == 0, "sleeps with the screen off, armed to wake on a KEY press");
    shot("36_sleeping", false);
    settings.sleepIdx = 5;
    simBatMv = 3100;
    slept = false;
    uint32_t t0 = millis();
    try { run(60000); } catch (SimSleep&) { slept = true; }
    check(slept && millis() - t0 >= 20000, "low battery sleeps, after %u s of low readings", (millis() - t0) / 1000);
    shot("37_battery_low", false);
    simBatMv = 3900;
    for (int i = 0; i < 20; i++) { try { run(1000); } catch (SimSleep&) {} }

    // Something in a pocket holding KEY down. The firmware used to wait for
    // the release with no limit, so the "Sleeping" screen stayed lit for as
    // long as KEY was held. Arming the usual wake (KEY low) instead would
    // wake the reader straight back up.
    printf("Sleep with KEY held down\n");
    toMenu();
    tap(160, 12);  // an input, so the idle minute starts now
    settings.sleepIdx = 0;  // 1 minute
    simExt0Level = -1;
    btnDown[A] = true;
    t0 = millis();
    simDeadline = t0 + 10 * 60000;
    bool hung = false;
    slept = false;
    try { run(5 * 60000); } catch (SimSleep&) { slept = true; } catch (SimHang&) { hung = true; }
    simDeadline = 0;
    settings.sleepIdx = 5;
    check(slept && !hung, "auto-sleep still happens with KEY held%s", hung ? " (hung waiting for the release)" : "");
    check(slept && millis() - t0 > 60000 && millis() - t0 < 66000, "the Sleeping screen stays up only a few seconds (asleep %u s after KEY went down)", (millis() - t0) / 1000);
    check(slept && !simLcdPower && tft.brightness == 0, "asleep with the screen off");
    check(slept && simExt0Level == 1, "the wake is armed for KEY being let go, not for KEY low");
    // Each wake below starts the firmware again from setup(), as the chip does.
    simWakeCause = ESP_SLEEP_WAKEUP_EXT0;
    bool slept2 = false;  // the release wake, but KEY reads down again (bounce, or still being pressed)
    try { setup(); } catch (SimSleep&) { slept2 = true; }
    check(slept2 && simExt0Level == 1 && !simLcdPower, "KEY down again at the release wake: back to sleep, still waiting for the release, display left off");
    btnDown[A] = false;
    slept2 = false;
    try { setup(); } catch (SimSleep&) { slept2 = true; }
    check(slept2 && simExt0Level == 0 && !simLcdPower, "KEY let go: back to sleep at once, display left off, armed for the next press");
    btnDown[A] = true;  // a real press
    slept2 = false;
    try { setup(); } catch (SimSleep&) { slept2 = true; }
    check(!slept2 && simLcdPower && tft.brightness > 0, "the next KEY press wakes the reader");
    settle();
    std::string sel0 = simSelLabel();
    run(300);
    btnDown[A] = false;
    run(150);
    settle();
    check(onList("Menu") && sel0 == simSelLabel(), "the wake press itself is ignored");
    press(A);
    check(simScreen() == READER, "a press after waking works (opens \"%s\")", sel0.c_str());
    simWakeCause = ESP_SLEEP_WAKEUP_UNDEFINED;
  } catch (SimSleep&) {
    check(false, "unexpected sleep");
  } catch (SimHang&) {
    check(false, "hung");
  }
  printf("%d checks, %d failed\n", checks, failures);
  return failures ? 1 : 0;
}
