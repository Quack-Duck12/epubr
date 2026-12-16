// Glue between a book's @font-face rules (found by the chapter parser) and the Fonts registry:
// finds the font files in the EPUB (undoing font obfuscation), and tells Fonts to load them.
#pragma once
#include "doc.h"
#include "epub.h"
#include "font.h"

namespace bookfonts {
// Makes env report the book's @font-face rules to fonts and resolve CSS font-family names against what it loaded.
// book and the flags must outlive the parseChapter call that uses env. While *enabled is false no book font of any
// kind is used and every run keeps the reader's own serif/sans.
// A family the book asks for but does not embed is looked up, in this order, among the fonts installed on the computer
// (*useSystem) and then epubr's own font folders (*usePacked, see fontlib.h). Null flags mean off.
void attach(DocEnv& env, Epub* book, Fonts& fonts, const bool* enabled, const bool* useSystem = nullptr, const bool* usePacked = nullptr);

// After a chapter was parsed: counts which families its text runs use (the last stage before drawing: a run's family is
// what the renderer picks the face by) and logs it.
void noteChapter(Fonts& fonts, const Chapter& ch, int chapter1, const std::string& path);
// When a book closes: one line per embedded font saying whether anything used it. Declared-but-unused fonts are a WARN.
void summarize(Fonts& fonts);
}
