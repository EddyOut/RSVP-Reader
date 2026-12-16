// Host stand-in for NVS: an in-memory key/value store.
#pragma once
#include <map>
#include <string>
#include "Arduino.h"

class Preferences {
 public:
  static std::map<std::string, std::string>& store() { static std::map<std::string, std::string> m; return m; }
  void begin(const char*, bool) {}
  template <typename T> T get(const char* k, T d) { auto i = store().find(k); return i == store().end() ? d : (T)strtoull(i->second.c_str(), nullptr, 10); }
  template <typename T> void put(const char* k, T v) { store()[k] = std::to_string((unsigned long long)v); }
  uint16_t getUShort(const char* k, uint16_t d) { return get<uint16_t>(k, d); }
  uint8_t getUChar(const char* k, uint8_t d) { return get<uint8_t>(k, d); }
  bool getBool(const char* k, bool d) { return get<int>(k, d) != 0; }
  uint64_t getULong64(const char* k, uint64_t d) { return get<uint64_t>(k, d); }
  String getString(const char* k, const char* d) { auto i = store().find(k); return i == store().end() ? String(d) : String(i->second); }
  void putUShort(const char* k, uint16_t v) { put(k, v); }
  void putUChar(const char* k, uint8_t v) { put(k, v); }
  void putBool(const char* k, bool v) { put(k, (int)v); }
  void putULong64(const char* k, uint64_t v) { put(k, v); }
  void putString(const char* k, const String& v) { store()[k] = v.c_str(); }
};
