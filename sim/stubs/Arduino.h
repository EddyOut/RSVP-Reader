// Host stand-in for the Arduino core, just enough for the reader's UI and
// storage code. Time is simulated: delay() advances the clock, nothing waits.
#pragma once
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

using std::max;
using std::min;
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#define LOW 0
#define HIGH 1
#define INPUT_PULLUP 5
#define OUTPUT 3
#define ADC_11db 3
#define TFT_BLACK 0x0000

// Versions the About screen prints (the real values come from the ESP32 core).
#define ESP_ARDUINO_VERSION_MAJOR 2
#define ESP_ARDUINO_VERSION_MINOR 0
#define ESP_ARDUINO_VERSION_PATCH 14
inline const char* esp_get_idf_version() { return "v4.4.6"; }

class String {
  std::string s_;

 public:
  String() {}
  String(const char* c) : s_(c ? c : "") {}
  String(const std::string& s) : s_(s) {}
  String(char c) : s_(1, c) {}
  String(int v) : s_(std::to_string(v)) {}
  String(unsigned v) : s_(std::to_string(v)) {}
  String(long v) : s_(std::to_string(v)) {}
  String(unsigned long v) : s_(std::to_string(v)) {}
  const char* c_str() const { return s_.c_str(); }
  size_t length() const { return s_.size(); }
  char operator[](size_t i) const { return s_[i]; }
  String& operator+=(const String& o) { s_ += o.s_; return *this; }
  String& operator+=(char c) { s_ += c; return *this; }
  bool operator==(const String& o) const { return s_ == o.s_; }
  bool operator!=(const String& o) const { return s_ != o.s_; }
  bool operator<(const String& o) const { return s_ < o.s_; }
  void remove(size_t i) { if (i < s_.size()) s_.erase(i); }
  String substring(size_t a, size_t b = std::string::npos) const { return a >= s_.size() ? String() : String(s_.substr(a, b == std::string::npos ? b : b - a)); }
  bool endsWith(const String& o) const { return s_.size() >= o.s_.size() && s_.compare(s_.size() - o.s_.size(), o.s_.size(), o.s_) == 0; }
  bool startsWith(const String& o) const { return s_.compare(0, o.s_.size(), o.s_) == 0; }
  int lastIndexOf(char c) const { size_t p = s_.rfind(c); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char* c) const { size_t p = s_.find(c); return p == std::string::npos ? -1 : (int)p; }
  long toInt() const { return atol(s_.c_str()); }
  void trim() {
    size_t a = s_.find_first_not_of(" \t\r\n"), b = s_.find_last_not_of(" \t\r\n");
    s_ = a == std::string::npos ? "" : s_.substr(a, b - a + 1);
  }
  friend String operator+(const String& a, const String& b) { return String(a.s_ + b.s_); }
  friend String operator+(const String& a, const char* b) { return String(a.s_ + b); }
  friend String operator+(const char* a, const String& b) { return String(std::string(a) + b.s_); }
};

uint32_t millis();
uint32_t micros();
bool setCpuFrequencyMhz(uint32_t mhz);
void delay(uint32_t ms);
void pinMode(int pin, int mode);
int digitalRead(int pin);
void digitalWrite(int pin, int v);
void analogReadResolution(int bits);
void analogSetPinAttenuation(int pin, int a);
uint32_t analogReadMilliVolts(int pin);
inline void* ps_malloc(size_t n) { return malloc(n); }

struct SerialStub {
  void begin(int) {}
  template <typename... A> void printf(const char* f, A... a) { ::printf(f, a...); }
};
extern SerialStub Serial;
