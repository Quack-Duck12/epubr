// Layout module behind the C interface of mod_layout.h.
#include <memory>
#include <mutex>
#include <unordered_map>

#include "chapter_flat.h"
#include "epubr/mod_layout.h"
#include "epubr/module_support.h"
#include "layout_impl.h"
#include "log.h"

namespace {
std::mutex g_mu;
std::unordered_map<const EpubrLayoutC*, std::unique_ptr<FlatLayout>> g_layouts;

const EpubrLayoutC* l_layout(const EpubrChapterC* ch, const EpubrLayoutParams* in, const EpubrMeasure* m) {
    if (!ch || !in || !m || !m->advance || !m->width || !m->ascent || !m->descent) return nullptr;
    try {
        Chapter c;
        unflatten(*ch, c);
        LayoutIn li;
        li.width = in->width; li.px = in->px; li.spacing = in->spacing; li.maxImgH = in->max_img_h; li.imgCap = in->img_cap;
        li.padTop = in->pad_top; li.padBottom = in->pad_bottom; li.align = in->align; li.bookLines = in->book_lines != 0;
        ImgDims dims = [m](const std::string& p, int& w, int& h) { return m->image_size && m->image_size(m->user, p.c_str(), &w, &h) != 0; };
        Layout out;
        layoutChapterImpl(*m, c, li, dims, out);
        auto fl = std::make_unique<FlatLayout>();
        fl->build(out);
        const EpubrLayoutC* v = fl->view();
        std::lock_guard<std::mutex> lk(g_mu);
        g_layouts[v] = std::move(fl);
        return v;
    } catch (const std::exception& ex) { elog::error(std::string("layout: exception: ") + ex.what()); }
    catch (...) { elog::error("layout: exception"); }
    return nullptr;
}
void l_free(const EpubrLayoutC* l) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_layouts.erase(l);
}

const EpubrLayoutApi API = {sizeof(EpubrLayoutApi), l_layout, l_free};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "layout_basic", EPUBR_KIND_LAYOUT, EPUBR_VERSION, &API, nullptr};
}  // namespace

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(layout_basic)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
