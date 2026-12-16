#pragma once
#include <Arduino.h>
#include <vector>
#include "config.h"

struct Settings {
  uint16_t wpm = WPM_DEFAULT;
  uint8_t fontSize = 1;     // 0 small, 1 medium, 2 large
  uint8_t sleepIdx = 2;     // index into SLEEP_MIN table
  uint8_t brightIdx = 3;    // index into BRIGHT table
  bool flip = false;
  bool swapButtons = false;
  String wifiSsid, wifiPass;
  String lastBook;
  uint64_t statWords = 0;   // words shown while playing (all books)
  uint64_t statMs = 0;      // time spent playing
};

struct Chapter { String title; uint32_t word; };

struct Book {
  bool loaded = false;
  String id, title, author;
  char* text = nullptr;        // whole book text in PSRAM
  size_t textLen = 0;
  uint32_t* words = nullptr;   // byte offset of each word; bit31 = paragraph ends after it
  uint32_t wordCount = 0;
  std::vector<Chapter> chapters;
  std::vector<uint32_t> bookmarks;
  uint32_t pos = 0;
};

struct BookInfo { String id, title, author; uint32_t words = 0, pos = 0; size_t bytes = 0; };

extern Settings settings;
extern Book book;

// storage.cpp
bool storageBegin();
void loadSettings();
void saveSettings();
void saveStats();
std::vector<BookInfo> listBooks();
bool bookExists(const String& id);
bool openBook(const String& id);
void closeBook();
void saveBookState();
bool deleteBook(const String& id);
size_t storageTotal();
size_t storageUsed();
size_t wordText(uint32_t i, char* out, size_t cap);
bool wordParaEnd(uint32_t i);
bool wordSentenceEnd(uint32_t i);
uint32_t sentenceStart(uint32_t i);
uint32_t sentenceEnd(uint32_t i);
int chapterAt(uint32_t pos);

// web.cpp
bool webStart();          // true = joined saved Wi-Fi, false = own hotspot
void webStop();
void webLoop();
String webIP();
bool webIsAP();
uint32_t webEventCount();
String webLastEvent();
uint32_t webStaJoins();
uint32_t webStaLeaves();
uint32_t webProbeReqs();
int webLastLeaveReason();
uint32_t webApAgeSec();
int webStaCount();

// touch.cpp
bool touchBegin();
bool touchRead(int16_t& rawX, int16_t& rawY);
void touchSleep();
uint8_t touchAddr();
