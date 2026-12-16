// Block list -> positioned lines (greedy wrap, justified). Pure CPU, no drawing.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "doc.h"
#include "font.h"

struct Word { float x; uint32_t off; uint16_t len; uint8_t style; uint16_t px; int32_t link = -1; uint16_t fam = 0; };  // link: index into Chapter::links; fam: book font family (0 = the reader's own)

struct Line {
    float y, h, base;       // top, height, baseline (document space)
    uint32_t w0; uint16_t n;  // word range
    uint8_t kind;           // 0 text, 1 image, 2 rule
    int img;                // index into Layout::images
    float x, w;             // image / rule placement
};

struct Layout {
    std::string pool;
    std::vector<Word> words;
    std::vector<Line> lines;
    std::vector<float> blockY;
    std::vector<std::string> images;
    float height = 0;
    void clear() { pool.clear(); words.clear(); lines.clear(); blockY.clear(); images.clear(); height = 0; }
};

struct LayoutIn {
    float width;       // column width in px
    int px;            // body em size in px
    float spacing;     // line height multiplier
    float maxImgH;
    float imgCap;      // max image upscale
    float padTop, padBottom;
    uint8_t align = 0;     // 0 follow the book's own text-align, 1 justify, 2 left
    bool bookLines = true; // use the book's line-height where it gives one (spacing is the fallback)
};

using ImgDims = std::function<bool(const std::string&, int&, int&)>;

void layoutChapter(Fonts& f, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& out);
