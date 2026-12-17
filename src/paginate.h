// Page mode layout: where the lines and pages of a book break.
//
// The reading place is a word index, never a page number. Pages are worked
// out from the start of a section (a chapter, or part of a very long one), so
// the same word is always on the same page for a given text size, whichever
// way it was reached.
//
// Pure C++ (no display, no Arduino) so it is tested on a PC:  pio test -e native
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <vector>

static const uint32_t PG_PARA = 0x80000000UL;  // in a word offset: a paragraph ends after this word
static const uint32_t PG_OFFSET = 0x7FFFFFFFUL;
static const uint32_t PG_SECTION_WORDS = 20000;  // longest stretch laid out in one go
static const int PG_MAX_LINES = 12;
static const int PG_WORD_CHARS = 63;             // as much of one word as the reader draws

// The book as storage.cpp holds it: NUL-terminated text and the byte offset
// of each word, with PG_PARA set on the last word of a paragraph.
struct PageText { const char* text; const uint32_t* words; uint32_t count; };
// Width in pixels of each character from 0x20 (space) to 0x7F.
struct PageFont { uint8_t adv[96]; };
struct PageGeom { uint16_t width; uint8_t lines; uint8_t indent; };
// One line of a page: words first..first+n-1, the first drawn x pixels in.
struct PageLine { uint32_t first; uint16_t n; uint16_t x; };

int pgWordWidth(const PageText& t, const PageFont& f, uint32_t w);

// The section [a, b) holding word w, inside the chapter [chapStart, chapEnd).
// A chapter is one section unless it is longer than PG_SECTION_WORDS, when it
// is cut at paragraph starts.
void pgSection(const PageText& t, uint32_t chapStart, uint32_t chapEnd, uint32_t w, uint32_t& a, uint32_t& b);

// Lays out one page starting at word `from` in the section [secStart, end).
// Returns the first word of the next page (== end on the section's last
// page). Fills `lines` (room for g.lines entries) when given.
uint32_t pgLayout(const PageText& t, const PageFont& f, const PageGeom& g, uint32_t secStart, uint32_t from, uint32_t end,
                  PageLine* lines = nullptr, int* nLines = nullptr);

// The first word of every page in the section [a, b).
void pgPaginate(const PageText& t, const PageFont& f, const PageGeom& g, uint32_t a, uint32_t b, std::vector<uint32_t>& starts);

// Index of the page holding word w.
int pgPageOf(const std::vector<uint32_t>& starts, uint32_t w);

// Whether a chapter's short first paragraph is its heading: it is the chapter
// title (or one begins with the other, ignoring case, spacing and
// punctuation), or it does not end like a sentence ("CHAPTER ONE").
bool pgIsHeading(const char* para, const char* title);
