// Unit tests for the hotspot password generator. Run with: pio test -e native
#include <unity.h>
#include <string.h>
#include "../../src/appass.h"

void setUp() {}
void tearDown() {}

static uint32_t state;
static uint32_t lcg() { state = state * 1664525u + 1013904223u; return state; }
static uint32_t zeros() { return 0; }
static uint32_t ones() { return 0xFFFFFFFFu; }

void test_shape() {  // eight lowercase letters, consonant then vowel
  char p[AP_PASS_LEN + 1];
  for (uint32_t seed = 1; seed <= 2000; seed++) {
    state = seed;
    apPassMake(p, lcg);
    TEST_ASSERT_EQUAL(8, (int)strlen(p));
    for (int i = 0; i < AP_PASS_LEN; i++) {
      TEST_ASSERT_TRUE(p[i] >= 'a' && p[i] <= 'z');
      TEST_ASSERT_EQUAL(i % 2 == 1, strchr("aeiou", p[i]) != nullptr);
      TEST_ASSERT_NULL(strchr("lcqxy", p[i]));  // none of the letters that are easily confused
    }
    TEST_ASSERT_TRUE(apPassValid(p));
  }
}
void test_extreme_random_values_stay_in_range() {
  char p[AP_PASS_LEN + 1];
  apPassMake(p, zeros);
  TEST_ASSERT_EQUAL_STRING("babababa", p);
  apPassMake(p, ones);
  TEST_ASSERT_TRUE(apPassValid(p));
}
void test_every_letter_is_reachable() {  // the whole alphabet is used, so the count of combinations is as stated
  bool seenC[16] = {}, seenV[5] = {};
  char p[AP_PASS_LEN + 1];
  state = 12345;
  for (int n = 0; n < 500; n++) {
    apPassMake(p, lcg);
    for (int i = 0; i < AP_PASS_LEN; i += 2) {
      seenC[strchr(AP_PASS_CONSONANTS, p[i]) - AP_PASS_CONSONANTS] = true;
      seenV[strchr(AP_PASS_VOWELS, p[i + 1]) - AP_PASS_VOWELS] = true;
    }
  }
  for (bool b : seenC) TEST_ASSERT_TRUE(b);
  for (bool b : seenV) TEST_ASSERT_TRUE(b);
}
void test_passwords_differ() {
  char a[AP_PASS_LEN + 1], b[AP_PASS_LEN + 1];
  state = 1; apPassMake(a, lcg);
  state = 2; apPassMake(b, lcg);
  TEST_ASSERT_TRUE(strcmp(a, b) != 0);
}
void test_other_forms_are_rejected() {  // so an earlier firmware's password is replaced
  TEST_ASSERT_FALSE(apPassValid(nullptr));
  TEST_ASSERT_FALSE(apPassValid(""));
  TEST_ASSERT_FALSE(apPassValid("k7m2xq9rtw"));  // 1.1.0 style: ten mixed characters
  TEST_ASSERT_FALSE(apPassValid("tamobir"));     // too short
  TEST_ASSERT_FALSE(apPassValid("tamobiruu"));   // too long
  TEST_ASSERT_FALSE(apPassValid("Tamobiru"));    // capital
  TEST_ASSERT_FALSE(apPassValid("atmobiru"));    // wrong order
  TEST_ASSERT_FALSE(apPassValid("tamobi42"));    // digits
  TEST_ASSERT_TRUE(apPassValid("tamobiru"));
}

int main(int, char**) {
  UNITY_BEGIN();
  RUN_TEST(test_shape);
  RUN_TEST(test_extreme_random_values_stay_in_range);
  RUN_TEST(test_every_letter_is_reachable);
  RUN_TEST(test_passwords_differ);
  RUN_TEST(test_other_forms_are_rejected);
  return UNITY_END();
}
