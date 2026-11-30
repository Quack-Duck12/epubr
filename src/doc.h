// Chapter model: blocks of styled runs, built from the book's HTML and CSS (via lexbor).
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

// Run / word style bits. The low two bits select the font face; the rest are drawing flags.
enum { ST_BOLD = 1, ST_ITALIC = 2, ST_UC = 4, ST_UNDER = 8, ST_STRIKE = 16, ST_SUP = 32, ST_SUB = 64, ST_SC = 128 };
// ST_SC (small caps) only appears on runs; layout turns it into ST_UC words at a smaller size.

struct Run {
    std::string text;
    uint8_t st = 0;
    int link = -1;       // index into Chapter::links, -1 none
    float scale = 1.0f;  // font size relative to the reader's body size
};

struct Block {
    enum Kind : uint8_t { Para, Heading, Pre, Rule, Image } kind = Para;
    uint8_t level = 0;                   // heading level
    uint8_t align = 0;                   // 0 reader's default, 1 left, 2 center, 3 right, 4 justify
    float leftEm = 0, rightEm = 0;       // insets (margin + padding of the block and its ancestors), in body ems
    float leftFrac = 0, rightFrac = 0;   // the same, as a fraction of the column width
    float firstEm = 0, firstFrac = 0;    // text-indent (may be negative)
    float scale = 1.0f;                  // the block's own font size
    float before = 0, after = 0;         // margins above and below, in body ems
    bool pageBreak = false;              // page-break-before: always
    float imgEm = 0, imgFrac = 0;        // requested image width (0 = natural)
    std::vector<Run> runs;
    std::string img;                     // Image: zip path
};

struct Chapter {
    std::vector<Block> blocks;
    std::unordered_map<std::string, int> anchors;  // id -> block index
    std::vector<std::string> links;                // raw href of each <a href> in this chapter
};

// Cached, parsed stylesheets for one book (opaque).
struct CssCache;
struct CssCacheDeleter { void operator()(CssCache*) const; };
using CssCachePtr = std::unique_ptr<CssCache, CssCacheDeleter>;
CssCachePtr makeCssCache();

struct DocEnv {
    std::function<bool(const std::string& path, std::string& out)> read;  // read a file from the book
    CssCache* css = nullptr;
    bool useBookCss = true;   // false: ignore the book's stylesheets (reader defaults only)
};

// html: the chapter markup; dir: the chapter's folder inside the book (for resolving stylesheet and image paths)
void parseChapter(const std::string& html, const std::string& dir, Chapter& out, DocEnv& env);
