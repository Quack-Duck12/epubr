// Conversion between the program's C++ chapter and layout types and the flat C structs of the module interfaces.
#pragma once
#include <string>
#include <vector>
#include "doc.h"
#include "epubr/mod_format.h"
#include "epubr/mod_layout.h"
#include "layout_types.h"

// A chapter in flat form with its own storage; view() points into it.
class FlatChapter {
public:
    void build(const Chapter& ch);
    const EpubrChapterC* view() const { return &c_; }
private:
    std::vector<EpubrBlockC> blocks_;
    std::vector<EpubrRunC> runs_;
    std::vector<EpubrAnchorC> anchors_;
    std::vector<EpubrStrRef> links_;
    std::string pool_;
    EpubrChapterC c_{};
};
void unflatten(const EpubrChapterC& c, Chapter& out);

class FlatLayout {
public:
    void build(const Layout& l);
    const EpubrLayoutC* view() const { return &c_; }
private:
    std::vector<EpubrWordC> words_;
    std::vector<EpubrLineC> lines_;
    std::vector<const char*> images_;
    std::string pool_;
    std::vector<float> blockY_;
    std::vector<std::string> imageText_;
    EpubrLayoutC c_{};
};
void unflatten(const EpubrLayoutC& c, Layout& out);
