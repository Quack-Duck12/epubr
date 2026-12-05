// EPUB container: zip access, OPF spine, table of contents.
#pragma once
#include <cstdio>
#include <string>
#include <vector>
#include "miniz.h"

struct TocEntry {
    std::string label;
    int spine;          // index into Epub::spine
    std::string frag;   // anchor inside the chapter, may be empty
    int level;
};

struct Epub {
    std::string detail;                 // extra diagnostics when load() fails (for the log)
    std::vector<std::string> authors;   // every dc:creator, in order
    std::string title, author, publisher, language, coverPath, series;   // author: the authors joined with ", "
    float seriesNo = 0;                 // position in series, 0 if unknown
    std::vector<std::string> spine;     // zip paths in reading order
    std::vector<double> sizes;          // uncompressed bytes per spine item
    std::vector<TocEntry> toc;

    Epub() = default;
    Epub(const Epub&) = delete;
    Epub& operator=(const Epub&) = delete;
    ~Epub();

    bool load(const char* path, std::string& err, bool metaOnly = false);  // metaOnly: stop after metadata + cover
    bool read(const std::string& name, std::string& out);

private:
    mz_zip_archive zip_{};
    FILE* fp_ = nullptr;
    bool open_ = false;
    void parseNcx(const std::string& path, const std::vector<std::string>& idx);
    void parseNav(const std::string& path);
    int spineIndex(const std::string& path) const;
};

std::string resolvePath(const std::string& dir, const std::string& href);  // decoded, fragment stripped
std::string fragOf(const std::string& href);                                // decoded #fragment, "" if none
