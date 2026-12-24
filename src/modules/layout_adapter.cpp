// layout.h implemented over the layout module: the chapter is handed over in flat form, text is measured through callbacks
// into the program's fonts.
#include "layout.h"

#include "chapter_flat.h"
#include "log.h"
#include "modules.h"

namespace {
struct Ctx { Fonts* f; const ImgDims* dims; };
float adv(void* u, int st, int px, uint32_t cp, int fam) { return ((Ctx*)u)->f->adv(st, px, cp, fam); }
float width(void* u, const char* s, size_t n, int st, int px, int fam) { return ((Ctx*)u)->f->measure(s, n, st, px, fam); }
float asc(void* u, int st, int px, int fam) { return ((Ctx*)u)->f->ascent(st, px, fam); }
float desc(void* u, int st, int px, int fam) { return ((Ctx*)u)->f->descent(st, px, fam); }
int imageSize(void* u, const char* path, int* w, int* h) {
    const ImgDims* d = ((Ctx*)u)->dims;
    return d && *d && (*d)(path, *w, *h) ? 1 : 0;
}
}  // namespace

void layoutChapter(Fonts& f, const Chapter& ch, const LayoutIn& in, const ImgDims& dims, Layout& out) {
    out.clear();
    FlatChapter fc;
    fc.build(ch);
    EpubrLayoutParams p{};
    p.struct_size = sizeof p;
    p.width = in.width; p.px = in.px; p.spacing = in.spacing; p.max_img_h = in.maxImgH; p.img_cap = in.imgCap;
    p.pad_top = in.padTop; p.pad_bottom = in.padBottom; p.align = in.align; p.book_lines = in.bookLines ? 1 : 0;
    Ctx ctx{&f, &dims};
    EpubrMeasure m{&ctx, adv, width, asc, desc, imageSize};
    const EpubrLayoutC* l = modules::layout()->layout(fc.view(), &p, &m);
    if (!l) { elog::error("layout module returned no result"); return; }
    unflatten(*l, out);
    modules::layout()->free_layout(l);
}
