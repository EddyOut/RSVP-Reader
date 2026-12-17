// Unit tests for Page mode's layout: line and page breaks, sections.
// Run on a PC with:  pio test -e native
#include <unity.h>
#include <string>
#include <vector>
#include "../../src/paginate.cpp"

// A book built the way storage.cpp builds one: words split on white space,
// PG_PARA on the last word before a newline and on the last word of all.
struct TestBook {
  std::string text;
  std::vector<uint32_t> words;
  PageText t;
  explicit TestBook(const std::string& s) : text(s) {
    size_t n = text.size();
    for (size_t i = 0; i < n;) {
      while (i < n && pgWs(text[i])) i++;
      if (i >= n) break;
      uint32_t off = (uint32_t)i;
      while (i < n && !pgWs(text[i])) i++;
      bool para = false;
      size_t j = i;
      while (j < n && pgWs(text[j])) { if (text[j] == '\n') para = true; j++; }
      if (para || j >= n) off |= PG_PARA;
      words.push_back(off);
    }
    t = {text.c_str(), words.data(), (uint32_t)words.size()};
  }
};

static PageFont mono(int px) {  // every character the same width
  PageFont f;
  for (auto& a : f.adv) a = (uint8_t)px;
  return f;
}

// n words of `len` letters, a paragraph break after every `para` words (0 = none).
static std::string filler(int n, int len, int para) {
  std::string s;
  for (int i = 0; i < n; i++) {
    s += std::string(len, 'a' + i % 26);
    s += (para && (i + 1) % para == 0) ? '\n' : ' ';
  }
  return s;
}

void setUp() {}
void tearDown() {}

void test_word_width() {
  TestBook b("ab cde\nf");
  PageFont f = mono(10);
  f.adv['c' - 0x20] = 3;
  TEST_ASSERT_EQUAL(20, pgWordWidth(b.t, f, 0));
  TEST_ASSERT_EQUAL(23, pgWordWidth(b.t, f, 1));  // stops at the newline
  TEST_ASSERT_EQUAL(10, pgWordWidth(b.t, f, 2));  // and at the end of the text
}

void test_width_of_bytes_outside_ascii_and_of_very_long_words() {
  std::string s = "a\xC3\xA9 ";
  s += std::string(200, 'x');
  TestBook b(s);
  PageFont f = mono(10);
  f.adv['?' - 0x20] = 7;
  TEST_ASSERT_EQUAL(10 + 7 + 7, pgWordWidth(b.t, f, 0));          // unknown bytes count as "?"
  TEST_ASSERT_EQUAL(PG_WORD_CHARS * 10, pgWordWidth(b.t, f, 1));  // measured as far as it is drawn
}

void test_lines_break_at_the_width() {
  // "aaaa bbbb cccc dddd eeee": 40 px a word, 10 px a space, 100 px wide = 2 words a line.
  TestBook b(filler(5, 4, 0));
  PageGeom g = {100, 7, 0};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  uint32_t next = pgLayout(b.t, mono(10), g, 0, 0, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(5, next);
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL(0, lines[0].first); TEST_ASSERT_EQUAL(2, lines[0].n);
  TEST_ASSERT_EQUAL(2, lines[1].first); TEST_ASSERT_EQUAL(2, lines[1].n);
  TEST_ASSERT_EQUAL(4, lines[2].first); TEST_ASSERT_EQUAL(1, lines[2].n);
}

void test_a_word_that_exactly_fits_stays_on_the_line() {
  TestBook b("aaaa bbbbb cc");  // 40 + 10 + 50 = 100
  PageGeom g = {100, 7, 0};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  pgLayout(b.t, mono(10), g, 0, 0, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(2, lines[0].n);
}

void test_paragraphs_break_the_line_and_indent() {
  TestBook b("aa bb\ncc dd\nee");
  PageGeom g = {300, 7, 14};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  pgLayout(b.t, mono(10), g, 0, 0, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL(0, lines[0].x);   // the top of a section is flush left
  TEST_ASSERT_EQUAL(14, lines[1].x);
  TEST_ASSERT_EQUAL(14, lines[2].x);
  TEST_ASSERT_EQUAL(2, lines[1].first);
}

void test_indent_uses_up_width() {
  // After the break, two 40 px words need 90 px and only 100 - 20 are left.
  TestBook b("aa\nbbbb cccc dddd");
  PageGeom g = {100, 7, 20};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  pgLayout(b.t, mono(10), g, 0, 0, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(1, lines[1].n);
  TEST_ASSERT_EQUAL(2, lines[2].n);
  TEST_ASSERT_EQUAL(0, lines[2].x);  // a wrapped line is not indented
}

void test_a_page_that_starts_mid_paragraph_is_not_indented() {
  TestBook b("aa bb cc\ndd ee");
  PageGeom g = {300, 7, 14};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  pgLayout(b.t, mono(10), g, 0, 1, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(0, lines[0].x);
  pgLayout(b.t, mono(10), g, 0, 3, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(14, lines[0].x);  // but one that starts a paragraph is
}

void test_overlong_word_gets_its_own_line() {
  TestBook b("aa " + std::string(40, 'x') + " bb");
  PageGeom g = {100, 7, 0};
  PageLine lines[PG_MAX_LINES];
  int n = 0;
  uint32_t next = pgLayout(b.t, mono(10), g, 0, 0, b.t.count, lines, &n);
  TEST_ASSERT_EQUAL(3, next);
  TEST_ASSERT_EQUAL(3, n);
  TEST_ASSERT_EQUAL(1, lines[1].n);
}

void test_page_stops_at_the_line_count_and_at_the_section_end() {
  TestBook b(filler(40, 4, 0));  // 2 words a line
  PageGeom g = {100, 7, 0};
  TEST_ASSERT_EQUAL(14, pgLayout(b.t, mono(10), g, 0, 0, b.t.count));
  TEST_ASSERT_EQUAL(28, pgLayout(b.t, mono(10), g, 0, 14, b.t.count));
  TEST_ASSERT_EQUAL(10, pgLayout(b.t, mono(10), g, 0, 0, 10));  // a section that ends mid-page
}

void test_pages_cover_every_word_once_in_order() {
  TestBook b(filler(5000, 5, 37));
  PageFont f = mono(9);
  for (int k = 0; k < 96; k++) f.adv[k] = (uint8_t)(5 + k % 9);  // uneven widths
  PageGeom g = {308, 7, 14};
  std::vector<uint32_t> starts;
  pgPaginate(b.t, f, g, 0, b.t.count, starts);
  TEST_ASSERT_EQUAL(0, starts[0]);
  uint32_t at = 0;
  for (size_t k = 0; k < starts.size(); k++) {
    TEST_ASSERT_EQUAL(at, starts[k]);
    PageLine lines[PG_MAX_LINES];
    int n = 0;
    uint32_t next = pgLayout(b.t, f, g, 0, starts[k], b.t.count, lines, &n);
    TEST_ASSERT_TRUE(next > at);
    TEST_ASSERT_TRUE(n >= 1 && n <= g.lines);
    uint32_t w = at;
    for (int l = 0; l < n; l++) {  // the lines hold the page's words, in order, with none missing
      TEST_ASSERT_EQUAL(w, lines[l].first);
      w += lines[l].n;
    }
    TEST_ASSERT_EQUAL(next, w);
    at = next;
  }
  TEST_ASSERT_EQUAL(b.t.count, at);
}

void test_a_word_is_on_the_same_page_however_it_is_reached() {
  // Laying out from a page's first word gives the same page as paginating
  // the section from its start, so turning back and forth is stable.
  TestBook b(filler(900, 6, 23));
  PageGeom g = {308, 8, 12};
  std::vector<uint32_t> starts;
  pgPaginate(b.t, mono(7), g, 0, b.t.count, starts);
  for (uint32_t w = 0; w < b.t.count; w += 17) {
    int k = pgPageOf(starts, w);
    TEST_ASSERT_TRUE(starts[k] <= w);
    uint32_t next = pgLayout(b.t, mono(7), g, 0, starts[k], b.t.count);
    TEST_ASSERT_TRUE(w < next);
    if (k + 1 < (int)starts.size()) TEST_ASSERT_EQUAL(starts[k + 1], next);
  }
}

void test_page_of() {
  std::vector<uint32_t> starts = {100, 140, 175};
  TEST_ASSERT_EQUAL(0, pgPageOf(starts, 100));
  TEST_ASSERT_EQUAL(0, pgPageOf(starts, 139));
  TEST_ASSERT_EQUAL(1, pgPageOf(starts, 140));
  TEST_ASSERT_EQUAL(2, pgPageOf(starts, 175));
  TEST_ASSERT_EQUAL(2, pgPageOf(starts, 9999));
  TEST_ASSERT_EQUAL(0, pgPageOf(starts, 5));  // before the section: the first page, not page -1
}

void test_zero_lines_still_makes_progress() {
  TestBook b(filler(30, 4, 0));
  PageGeom g = {100, 0, 0};
  std::vector<uint32_t> starts;
  pgPaginate(b.t, mono(10), g, 0, b.t.count, starts);  // must not loop for ever
  TEST_ASSERT_EQUAL(15, (int)starts.size());
}

void test_a_short_chapter_is_one_section() {
  TestBook b(filler(300, 3, 10));
  uint32_t a = 99, e = 99;
  pgSection(b.t, 40, 250, 120, a, e);
  TEST_ASSERT_EQUAL(40, a);
  TEST_ASSERT_EQUAL(250, e);
}

void test_a_long_chapter_is_cut_at_paragraph_starts() {
  const int N = 50000, PARA = 37;
  TestBook b(filler(N, 2, PARA));
  uint32_t expect = 0, seen = 0;
  for (uint32_t w = 0; w < (uint32_t)N; w += 499) {
    uint32_t a = 0, e = 0;
    pgSection(b.t, 0, N, w, a, e);
    TEST_ASSERT_TRUE(a <= w && w < e);
    TEST_ASSERT_TRUE(e - a <= PG_SECTION_WORDS + PG_SECTION_WORDS / 10);
    if (a) TEST_ASSERT_EQUAL(0, a % PARA);  // starts where a paragraph starts
    if (a != expect) { TEST_ASSERT_EQUAL(seen, a); expect = a; }  // sections follow on from each other
    seen = e;
  }
  TEST_ASSERT_EQUAL(N, seen);
  // Every word of a section reports the same section.
  uint32_t a1, e1, a2, e2;
  pgSection(b.t, 0, N, 20000, a1, e1);
  pgSection(b.t, 0, N, e1 - 1, a2, e2);
  TEST_ASSERT_EQUAL(a1, a2);
  TEST_ASSERT_EQUAL(e1, e2);
}

void test_a_book_with_no_paragraph_breaks_is_still_cut() {
  const int N = 70000;
  TestBook b(filler(N, 1, 0));
  uint32_t a = 0, e = 0;
  pgSection(b.t, 0, N, 0, a, e);
  TEST_ASSERT_EQUAL(0, a);
  TEST_ASSERT_EQUAL(PG_SECTION_WORDS + PG_SECTION_WORDS / 10, e);
  pgSection(b.t, 0, N, N - 1, a, e);
  TEST_ASSERT_EQUAL(N, e);
  TEST_ASSERT_TRUE(e - a <= PG_SECTION_WORDS + PG_SECTION_WORDS / 10);
}

void test_section_end_is_clamped_to_the_book() {
  TestBook b(filler(100, 3, 0));
  uint32_t a = 0, e = 0;
  pgSection(b.t, 10, 5000, 50, a, e);
  TEST_ASSERT_EQUAL(10, a);
  TEST_ASSERT_EQUAL(100, e);
}

void test_heading_is_the_chapter_title() {
  TEST_ASSERT_TRUE(pgIsHeading("1. The Workshop ", "1. The Workshop"));
  TEST_ASSERT_TRUE(pgIsHeading("CHAPTER 1. Loomings.", "Chapter 1"));          // the title begins the paragraph
  TEST_ASSERT_TRUE(pgIsHeading("Chapter 1.", "Chapter 1. Loomings"));          // or the other way round
  TEST_ASSERT_TRUE(pgIsHeading("II.", "II"));                                  // a short one must match in full
  TEST_ASSERT_FALSE(pgIsHeading("I went out.", "I"));
  TEST_ASSERT_FALSE(pgIsHeading("...", "Chapter 1"));
}

void test_heading_without_a_matching_title() {
  TEST_ASSERT_TRUE(pgIsHeading("CHAPTER ONE ", "1. The Beginning"));
  TEST_ASSERT_TRUE(pgIsHeading("The Dial", ""));
  TEST_ASSERT_FALSE(pgIsHeading("Call me Ishmael. ", "Loomings"));             // a sentence
  TEST_ASSERT_FALSE(pgIsHeading("\"No.\"", "Loomings"));                       // a line of speech
  TEST_ASSERT_FALSE(pgIsHeading("What do you see?", ""));
  TEST_ASSERT_FALSE(pgIsHeading("", ""));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_word_width);
  RUN_TEST(test_width_of_bytes_outside_ascii_and_of_very_long_words);
  RUN_TEST(test_lines_break_at_the_width);
  RUN_TEST(test_a_word_that_exactly_fits_stays_on_the_line);
  RUN_TEST(test_paragraphs_break_the_line_and_indent);
  RUN_TEST(test_indent_uses_up_width);
  RUN_TEST(test_a_page_that_starts_mid_paragraph_is_not_indented);
  RUN_TEST(test_overlong_word_gets_its_own_line);
  RUN_TEST(test_page_stops_at_the_line_count_and_at_the_section_end);
  RUN_TEST(test_pages_cover_every_word_once_in_order);
  RUN_TEST(test_a_word_is_on_the_same_page_however_it_is_reached);
  RUN_TEST(test_page_of);
  RUN_TEST(test_zero_lines_still_makes_progress);
  RUN_TEST(test_a_short_chapter_is_one_section);
  RUN_TEST(test_a_long_chapter_is_cut_at_paragraph_starts);
  RUN_TEST(test_a_book_with_no_paragraph_breaks_is_still_cut);
  RUN_TEST(test_section_end_is_clamped_to_the_book);
  RUN_TEST(test_heading_is_the_chapter_title);
  RUN_TEST(test_heading_without_a_matching_title);
  return UNITY_END();
}
