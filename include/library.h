// The library model shared by the app and the database layer.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

struct Mark {
    std::string path;     // the book's path
    int chap = 0;         // where the bookmark is: chapter and fraction (stable when the font size changes)
    float frac = 0;
    std::string label;
    int page = 0;         // page number at the time (informational)
    long long bookId = 0; // database id of the book
};

struct Recent {
    std::string path, title;
    int chap = 0;
    float frac = 0, prog = 0;
    std::vector<std::string> authors{};
    std::string cat{}, tags{}, series{};   // tags: comma separated; series: "Top.Sub.Subsub"
    float seriesNo = 0;
    long long last = 0, added = 0;         // unix time last read / added to the library
    int totalPages = 0, lastPage = 0;      // pages of the chapter being read when last saved (informational)
    std::string pkey{};                    // cached comparison key of the path
    long long dbId = 0;                    // row id in the database, 0 = not stored yet
    std::string sig{};                     // what was last written to the database
    int8_t miss = -1;                      // file check: -1 unknown, 0 present, 1 missing
    std::string hash{};                    // SHA-256 of the whole .epub file: 32 raw bytes, empty until computed (hash.h)
    long long fsize = 0, fmtime = 0;       // file size and modified time when the hash was computed: a change means "hash again"
    int totalChapters = 0;                 // chapters (spine items) in the book, 0 = not known yet
};

// "Warhammer.Warhammer 40,000.Horus Heresy" -> its levels. A dot separates levels unless it is followed by a space
// ("Dr. Who") or sits between digits ("Vol 1.5").
std::vector<std::string> seriesParts(const std::string& s);
std::string seriesJoin(const std::vector<std::string>& v, size_t n);
std::string authorText(const Recent& r);   // "A, B"
