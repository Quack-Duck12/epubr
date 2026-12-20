// Block list -> positioned lines (greedy wrap, justified). Pure CPU, no drawing. The work is done by the layout module.
#pragma once
#include "font.h"
#include "layout_types.h"
void layoutChapter(Fonts& f, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& out);
