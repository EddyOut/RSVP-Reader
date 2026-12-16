// Books live in LittleFS:
//   /b/<id>.txt   clean text: words separated by spaces, paragraphs by '\n'
//   /b/<id>.json  {"title","author","words","chapters":[[title, wordIndex], ...]}
//   /s/<id>.json  {"pos": wordIndex, "bm": [wordIndex, ...]}
// Settings and stats live in NVS (Preferences).
#include <LittleFS.h>
#include <Preferences.h>
#include <ArduinoJson.h>
#include <algorithm>
#include "app.h"

static Preferences prefs;

static String txtPath(const String& id) { return "/b/" + id + ".txt"; }
static String metaPath(const String& id) { return "/b/" + id + ".json"; }
static String statePath(const String& id) { return "/s/" + id + ".json"; }

bool storageBegin() {
  if (!LittleFS.begin(true)) return false;
  if (!LittleFS.exists("/b")) LittleFS.mkdir("/b");
  if (!LittleFS.exists("/s")) LittleFS.mkdir("/s");
  return true;
}

size_t storageTotal() { return LittleFS.totalBytes(); }
size_t storageUsed() { return LittleFS.usedBytes(); }

void loadSettings() {
  prefs.begin("rsvp", false);
  settings.wpm = constrain(prefs.getUShort("wpm", WPM_DEFAULT), WPM_MIN, WPM_MAX);
  settings.fontSize = min<uint8_t>(prefs.getUChar("font", 1), 2);
  settings.sleepIdx = min<uint8_t>(prefs.getUChar("sleep", 5), 5);
  // One-time change: set auto-sleep to Never so setup is not interrupted.
  if (!prefs.getBool("sleepv2", false)) {
    settings.sleepIdx = 5;  // Never
    prefs.putUChar("sleep", settings.sleepIdx);
    prefs.putBool("sleepv2", true);
  }
  settings.brightIdx = min<uint8_t>(prefs.getUChar("bright", 3), 3);
  settings.flip = prefs.getBool("flip", false);
  settings.swapButtons = prefs.getBool("swap", false);
  settings.wifiSsid = prefs.getString("ssid", "");
  settings.wifiPass = prefs.getString("pass", "");
  settings.lastBook = prefs.getString("last", "");
  settings.statWords = prefs.getULong64("swords", 0);
  settings.statMs = prefs.getULong64("sms", 0);
}

void saveSettings() {
  prefs.putUShort("wpm", settings.wpm);
  prefs.putUChar("font", settings.fontSize);
  prefs.putUChar("sleep", settings.sleepIdx);
  prefs.putUChar("bright", settings.brightIdx);
  prefs.putBool("flip", settings.flip);
  prefs.putBool("swap", settings.swapButtons);
  prefs.putString("ssid", settings.wifiSsid);
  prefs.putString("pass", settings.wifiPass);
  prefs.putString("last", settings.lastBook);
}

void saveStats() {
  prefs.putULong64("swords", settings.statWords);
  prefs.putULong64("sms", settings.statMs);
  prefs.putUShort("wpm", settings.wpm);
}

static void readState(const String& id, uint32_t& pos, std::vector<uint32_t>* bms) {
  pos = 0;
  File f = LittleFS.open(statePath(id), "r");
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f) == DeserializationError::Ok) {
    pos = doc["pos"] | 0;
    if (bms) {
      bms->clear();
      for (JsonVariant v : doc["bm"].as<JsonArray>()) bms->push_back(v.as<uint32_t>());
    }
  }
  f.close();
}

bool bookExists(const String& id) { return LittleFS.exists(metaPath(id)) && LittleFS.exists(txtPath(id)); }

std::vector<BookInfo> listBooks() {
  std::vector<BookInfo> out;
  File dir = LittleFS.open("/b");
  if (!dir || !dir.isDirectory()) return out;
  JsonDocument filter;
  filter["title"] = true;
  filter["author"] = true;
  filter["words"] = true;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    if (slash >= 0) name = name.substring(slash + 1);
    if (!name.endsWith(".json")) { f.close(); continue; }
    BookInfo bi;
    bi.id = name.substring(0, name.length() - 5);
    JsonDocument doc;
    if (deserializeJson(doc, f, DeserializationOption::Filter(filter)) == DeserializationError::Ok) {
      bi.title = (const char*)(doc["title"] | "Untitled");
      bi.author = (const char*)(doc["author"] | "");
      bi.words = doc["words"] | 0;
    }
    f.close();
    File t = LittleFS.open(txtPath(bi.id), "r");
    if (!t) continue;  // incomplete upload
    bi.bytes = t.size();
    t.close();
    readState(bi.id, bi.pos, nullptr);
    out.push_back(bi);
  }
  std::sort(out.begin(), out.end(), [](const BookInfo& a, const BookInfo& b) { return a.title < b.title; });
  return out;
}

void closeBook() {
  if (book.text) free(book.text);
  if (book.words) free(book.words);
  book = Book();
}

static inline bool isWs(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

static void* bigAlloc(size_t n) {
  void* p = ps_malloc(n);
  if (!p) p = malloc(n);
  return p;
}

bool openBook(const String& id) {
  closeBook();
  File t = LittleFS.open(txtPath(id), "r");
  if (!t) return false;
  size_t n = t.size();
  if (n == 0 || n > MAX_BOOK_BYTES) { t.close(); return false; }
  char* text = (char*)bigAlloc(n + 1);
  if (!text) { t.close(); return false; }
  size_t got = 0;
  while (got < n) {
    int r = t.read((uint8_t*)text + got, min<size_t>(32768, n - got));
    if (r <= 0) break;
    got += r;
  }
  t.close();
  text[got] = 0;
  n = got;

  // Pass 1: count words. Pass 2: record offsets (+ paragraph flag).
  uint32_t count = 0;
  for (size_t i = 0; i < n;) {
    while (i < n && isWs(text[i])) i++;
    if (i >= n) break;
    count++;
    while (i < n && !isWs(text[i])) i++;
  }
  if (count == 0) { free(text); return false; }
  uint32_t* offs = (uint32_t*)bigAlloc(sizeof(uint32_t) * count);
  if (!offs) { free(text); return false; }
  uint32_t w = 0;
  for (size_t i = 0; i < n && w < count;) {
    while (i < n && isWs(text[i])) i++;
    if (i >= n) break;
    offs[w] = (uint32_t)i;
    while (i < n && !isWs(text[i])) i++;
    bool para = false;
    size_t j = i;
    while (j < n && isWs(text[j])) { if (text[j] == '\n') para = true; j++; }
    if (para || j >= n) offs[w] |= 0x80000000UL;
    w++;
  }

  book.text = text;
  book.textLen = n;
  book.words = offs;
  book.wordCount = count;
  book.id = id;

  File m = LittleFS.open(metaPath(id), "r");
  if (m) {
    JsonDocument doc;
    if (deserializeJson(doc, m) == DeserializationError::Ok) {
      book.title = (const char*)(doc["title"] | "Untitled");
      book.author = (const char*)(doc["author"] | "");
      for (JsonVariant c : doc["chapters"].as<JsonArray>()) {
        uint32_t wi = c[1] | 0;
        if (wi >= count) continue;
        book.chapters.push_back({String((const char*)(c[0] | "")), wi});
      }
    }
    m.close();
  }
  if (book.title.length() == 0) book.title = "Untitled";
  readState(id, book.pos, &book.bookmarks);
  if (book.pos >= count) book.pos = count - 1;
  book.bookmarks.erase(std::remove_if(book.bookmarks.begin(), book.bookmarks.end(), [count](uint32_t b) { return b >= count; }), book.bookmarks.end());
  std::sort(book.bookmarks.begin(), book.bookmarks.end());
  book.loaded = true;
  if (settings.lastBook != id) { settings.lastBook = id; saveSettings(); }
  return true;
}

void saveBookState() {
  if (!book.loaded) return;
  JsonDocument doc;
  doc["pos"] = book.pos;
  JsonArray a = doc["bm"].to<JsonArray>();
  for (uint32_t b : book.bookmarks) a.add(b);
  String tmp = statePath(book.id) + ".tmp";
  File f = LittleFS.open(tmp, "w");
  if (!f) return;
  serializeJson(doc, f);
  f.close();
  LittleFS.remove(statePath(book.id));
  LittleFS.rename(tmp, statePath(book.id));
}

bool deleteBook(const String& id) {
  bool ok = LittleFS.remove(txtPath(id));
  LittleFS.remove(metaPath(id));
  LittleFS.remove(statePath(id));
  if (settings.lastBook == id) { settings.lastBook = ""; saveSettings(); }
  return ok;
}

// ---------------------------------------------------------------------------
// Word helpers
// ---------------------------------------------------------------------------
size_t wordText(uint32_t i, char* out, size_t cap) {
  if (!book.loaded || i >= book.wordCount || cap == 0) { if (cap) out[0] = 0; return 0; }
  const char* p = book.text + (book.words[i] & 0x7FFFFFFFUL);
  size_t n = 0;
  while (*p && !isWs(*p) && n < cap - 1) out[n++] = *p++;
  out[n] = 0;
  return n;
}

bool wordParaEnd(uint32_t i) { return book.loaded && i < book.wordCount && (book.words[i] & 0x80000000UL); }

static const char* ABBREV[] = {"mr", "mrs", "ms", "dr", "st", "jr", "sr", "vs", "etc", "prof", "gen", "col", "capt", "lt", "sgt", "mt", "no", "e.g", "i.e", "fig", "vol", "ch", nullptr};

bool wordSentenceEnd(uint32_t i) {
  if (wordParaEnd(i)) return true;
  char w[64];
  int n = (int)wordText(i, w, sizeof w);
  while (n > 0 && strchr("\"')]*", w[n - 1])) n--;
  if (n == 0) return false;
  char c = w[n - 1];
  if (c == '!' || c == '?') return true;
  if (c != '.') return false;
  if (n >= 3 && w[n - 2] == '.' && w[n - 3] == '.') return true;  // ellipsis
  // single initial like "J." is not a sentence end
  int s = 0;
  while (s < n && strchr("\"'([", w[s])) s++;
  if (n - 1 - s == 1 && isupper((uint8_t)w[s])) return false;
  char low[64];
  int k = 0;
  for (int j = s; j < n - 1 && k < 63; j++) low[k++] = tolower((uint8_t)w[j]);
  low[k] = 0;
  for (int a = 0; ABBREV[a]; a++) if (strcmp(low, ABBREV[a]) == 0) return false;
  return true;
}

uint32_t sentenceStart(uint32_t i) {
  if (!book.loaded) return 0;
  uint32_t j = i;
  while (j > 0 && !wordSentenceEnd(j - 1) && i - j < 80) j--;
  return j;
}

uint32_t sentenceEnd(uint32_t i) {
  if (!book.loaded) return 0;
  uint32_t j = i;
  while (j + 1 < book.wordCount && !wordSentenceEnd(j) && j - i < 80) j++;
  return j;
}

int chapterAt(uint32_t pos) {
  int idx = -1;
  for (size_t c = 0; c < book.chapters.size(); c++) {
    if (book.chapters[c].word <= pos) idx = (int)c;
    else break;
  }
  return idx;
}
