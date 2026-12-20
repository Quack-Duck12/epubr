// Internal to the layout module.
#pragma once
#include "epubr/mod_layout.h"
#include "layout_types.h"
void layoutChapterImpl(const EpubrMeasure& m, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& out);
