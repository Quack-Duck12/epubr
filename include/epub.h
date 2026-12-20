// An open book. The work is done by a format module (EPUB today); this class keeps its handle and mirrors the
// book's metadata, so the rest of the program reads fields and calls read() as it always did.
#pragma once
#include <string>
#include <vector>
#include "booktypes.h"
#include "bookpath.h"
#include "doc.h"

struct Epub {
    std::string detail;                 // extra diagnostics when load() fails (for the log)
    std::vector<std::string> authors;   // every author, in order
    std::string title, author, publisher, language, coverPath, series;   // author: the authors joined with ", "
    float seriesNo = 0;                 // position in series, 0 if unknown
    std::vector<std::string> spine;     // paths in reading order
    std::vector<double> sizes;          // uncompressed bytes per spine item
    std::vector<double> csizes;         // compressed sizes, for layout-independent page counts
    std::vector<TocEntry> toc;
    std::vector<std::string> fontFiles; // font resources the book declares
    Epub() = default;
    Epub(const Epub&) = delete;
    Epub& operator=(const Epub&) = delete;
    ~Epub();
    bool load(const char* path, std::string& err, bool metaOnly = false);  // metaOnly: metadata, cover, chapter list and sizes; no table of contents
    bool read(const std::string& name, std::string& out);                   // a file inside the book
    bool readFont(const std::string& path, std::string& out, std::string& err);   // a font, de-obfuscated if the book mangles it
    std::string findFont(const std::string& path) const;                    // the book's font a stylesheet's url() means, "" if none
    // The chapter at spine index idx as blocks of runs. env carries the book-CSS switch and the embedded-font hooks.
    bool loadChapter(int idx, const DocEnv& env, Chapter& out, std::string& err);
private:
    void* h_ = nullptr;
    const void* api_ = nullptr;
    void closeHandle();
};
