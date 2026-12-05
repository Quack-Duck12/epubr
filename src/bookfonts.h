// Glue between a book's @font-face rules (found by the chapter parser) and the Fonts registry:
// finds the font files in the EPUB (undoing font obfuscation), and tells Fonts to load them.
#pragma once
#include "doc.h"
#include "epub.h"
#include "font.h"

namespace bookfonts {
// Makes env report the book's @font-face rules to fonts and resolve CSS font-family names against what it loaded.
// book and enabled must outlive the parseChapter call that uses env. While *enabled is false no embedded font is
// loaded or used and every run keeps the reader's own serif/sans.
void attach(DocEnv& env, Epub* book, Fonts& fonts, const bool* enabled);
}
