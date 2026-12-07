// Page numbers that belong to the book, not to the screen.
//
// A reflowed book has no fixed pages: how many screens a chapter takes depends on the font, the window and the margins.
// Counting those would give a different "245 / 800" on every device and after every change of text size. Instead a page
// here is a fixed amount of the book itself, 1024 bytes of a chapter as it is stored in the EPUB archive (its compressed
// size), at least one page per chapter. This is the way Adobe's reading engine and Readium number the pages of a
// reflowable book, so the same file gets the same total in any reader that uses it, whatever the font size. (The number
// changes if the file is re-zipped with other compression, never if it is renamed or moved.)
//
// Reading position inside a chapter is a fraction 0..1 (the reader's scroll position), mapped onto that chapter's pages.
#pragma once
#include <vector>

namespace pages {

const double PAGE_BYTES = 1024.0;

int chapterPages(double archiveBytes);   // ceil(bytes / 1024), at least 1

struct Model {
    std::vector<int> per;            // pages in each chapter
    std::vector<long long> before;   // pages before each chapter
    long long total = 0;
    bool empty() const { return per.empty(); }
};
Model build(const std::vector<double>& archiveBytesPerChapter);
int total(const std::vector<double>& archiveBytesPerChapter);

struct Where {
    int page = 0;           // the page being read, 1..totalPages
    int totalPages = 0;
    int chapter = 0;        // 1..totalChapters
    int totalChapters = 0;
    double fraction = 0;    // 0..1 of the whole book, for a progress bar
};
// chapter0: zero-based chapter index; frac: 0 at the start of the chapter, 1 at its end
Where at(const Model& m, int chapter0, double frac);

// the inverse, for a slider: where in the book a 0..1 fraction is
struct Spot { int chapter0 = 0; double frac = 0; };
Spot seek(const Model& m, double bookFraction);

}  // namespace pages
