#pragma once
// Hotspot password. Plain C++ with no hardware dependencies, so it can be
// unit-tested on a PC (see test/test_appass).
//
// The password is made to be typed: lowercase letters only, alternating
// consonant and vowel so it reads as syllables ("tamobiru"), with no letters
// that are easily confused on a small screen (l, c/k, q, x, y). A phone never
// has to switch keyboards for it.
//
// The price is strength. Eight such letters give 80^4 = about 41 million
// combinations: enough to keep neighbours and passers-by off the hotspot, not
// enough to stop someone who records a phone joining and then tries every
// combination offline. See README, "Security notes".
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define AP_PASS_LEN 8  // WPA2 needs at least 8; must be even

static const char AP_PASS_CONSONANTS[] = "bdfghjkmnprstvwz";  // 16
static const char AP_PASS_VOWELS[] = "aeiou";

// out must hold AP_PASS_LEN + 1 bytes. rnd() returns 32 random bits.
inline void apPassMake(char* out, uint32_t (*rnd)()) {
  for (int i = 0; i < AP_PASS_LEN; i += 2) {
    uint32_t r = rnd();
    out[i] = AP_PASS_CONSONANTS[r % 16];
    out[i + 1] = AP_PASS_VOWELS[(r >> 8) % 5];
  }
  out[AP_PASS_LEN] = 0;
}

// True if s is a password apPassMake could have produced. A stored password
// in any other form (an earlier firmware's, or a corrupted one) is replaced.
inline bool apPassValid(const char* s) {
  if (!s || strlen(s) != AP_PASS_LEN) return false;
  for (int i = 0; i < AP_PASS_LEN; i++)
    if (!s[i] || !strchr(i % 2 ? AP_PASS_VOWELS : AP_PASS_CONSONANTS, s[i])) return false;
  return true;
}
