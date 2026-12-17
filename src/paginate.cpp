#include "paginate.h"
#include <algorithm>
#include <string.h>

static inline bool pgWs(char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }

int pgWordWidth(const PageText& t, const PageFont& f, uint32_t w) {
  const unsigned char* p = (const unsigned char*)t.text + (t.words[w] & PG_OFFSET);
  int px = 0;
  for (int n = 0; *p && !pgWs((char)*p) && n < PG_WORD_CHARS; p++, n++) {
    unsigned c = *p;
    px += f.adv[c >= 0x20 && c < 0x80 ? c - 0x20 : '?' - 0x20];
  }
  return px;
}

void pgSection(const PageText& t, uint32_t chapStart, uint32_t chapEnd, uint32_t w, uint32_t& a, uint32_t& b) {
  if (chapEnd > t.count) chapEnd = t.count;
  a = chapStart;
  for (;;) {
    if (chapEnd - a <= PG_SECTION_WORDS) break;
    uint32_t cut = a + PG_SECTION_WORDS;
    // Prefer a paragraph start, but do not look for one for ever: a book
    // with no paragraph breaks is cut where it stands.
    uint32_t lim = std::min(chapEnd, cut + PG_SECTION_WORDS / 10);
    while (cut < lim && !(t.words[cut - 1] & PG_PARA)) cut++;
    if (cut >= chapEnd) break;
    if (w < cut) { b = cut; return; }
    a = cut;
  }
  b = chapEnd;
}

uint32_t pgLayout(const PageText& t, const PageFont& f, const PageGeom& g, uint32_t secStart, uint32_t from, uint32_t end,
                  PageLine* lines, int* nLines) {
  const int space = f.adv[0];
  uint32_t i = from;
  int n = 0;
  for (; n < g.lines && i < end; n++) {
    // A new paragraph is indented, except at the top of a section (a
    // chapter heading sits flush left).
    int x = (i > secStart && (t.words[i - 1] & PG_PARA)) ? g.indent : 0;
    PageLine line = {i, 0, (uint16_t)x};
    while (i < end) {
      int ww = pgWordWidth(t, f, i);
      if (line.n && x + ww > g.width) break;  // a word wider than the line still gets a line of its own
      x += ww + space;
      line.n++;
      if (t.words[i++] & PG_PARA) break;
    }
    if (lines) lines[n] = line;
  }
  if (nLines) *nLines = n;
  return i;
}

void pgPaginate(const PageText& t, const PageFont& f, const PageGeom& g, uint32_t a, uint32_t b, std::vector<uint32_t>& starts) {
  starts.clear();
  PageGeom geom = g;
  if (geom.lines < 1) geom.lines = 1;  // every page must take at least one word
  for (uint32_t i = a; i < b;) {
    starts.push_back(i);
    i = pgLayout(t, f, geom, a, i, b);
  }
  if (starts.empty()) starts.push_back(a);
}

int pgPageOf(const std::vector<uint32_t>& starts, uint32_t w) {
  auto it = std::upper_bound(starts.begin(), starts.end(), w);
  return it == starts.begin() ? 0 : (int)(it - starts.begin()) - 1;
}

// Letters and digits only, lower case.
static size_t pgSquash(const char* s, char* out, size_t cap) {
  size_t n = 0;
  for (; *s && n + 1 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'A' && c <= 'Z') c += 32;
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out[n++] = (char)c;
  }
  out[n] = 0;
  return n;
}

bool pgIsHeading(const char* para, const char* title) {
  char a[96], b[96];
  size_t na = pgSquash(para, a, sizeof a), nb = pgSquash(title, b, sizeof b);
  if (!na) return false;
  if (nb) {
    if (na == nb && !memcmp(a, b, na)) return true;
    size_t m = na < nb ? na : nb;
    if (na != nb && m >= 4 && !memcmp(a, b, m)) return true;  // "Chapter 1" and "Chapter 1. Loomings"
  }
  // Not the title: a heading all the same unless it ends like a sentence or a line of speech.
  size_t len = strlen(para);
  while (len && pgWs(para[len - 1])) len--;
  unsigned char last = len ? (unsigned char)para[len - 1] : 0;
  return (last >= 'A' && last <= 'Z') || (last >= 'a' && last <= 'z') || (last >= '0' && last <= '9');
}
