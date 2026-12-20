// epub.h implemented over the format modules.
#include "epub.h"

#include "chapter_flat.h"
#include "log.h"
#include "modules.h"
#include "platform.h"

namespace {
const EpubrFormatApi* A(const void* p) { return (const EpubrFormatApi*)p; }
}

Epub::~Epub() { closeHandle(); }

void Epub::closeHandle() {
    if (h_ && api_) A(api_)->close(h_);
    h_ = nullptr; api_ = nullptr;
}

bool Epub::load(const char* path, std::string& err, bool metaOnly) {
    closeHandle();
    authors.clear(); spine.clear(); sizes.clear(); csizes.clear(); toc.clear(); fontFiles.clear();
    title = author = publisher = language = coverPath = series = detail = "";
    seriesNo = 0;
    const EpubrFormatApi* f = modules::formatFor(path ? path : "");
    if (!f) { err = "No book format module can open this file"; return false; }
    char e[1024] = "", d[4096] = "";
    void* h = f->open(path, metaOnly ? 1 : 0, e, sizeof e, d, sizeof d);
    detail = d;
    if (!h) { err = e; return false; }
    h_ = h; api_ = f;
    const EpubrBookInfo* i = f->info(h);
    title = i->title ? i->title : ""; author = i->author ? i->author : ""; publisher = i->publisher ? i->publisher : "";
    language = i->language ? i->language : ""; coverPath = i->cover_path ? i->cover_path : ""; series = i->series ? i->series : "";
    seriesNo = i->series_no;
    for (uint32_t k = 0; k < i->n_authors; ++k) authors.push_back(i->authors[k]);
    for (uint32_t k = 0; k < i->n_spine; ++k) { spine.push_back(i->spine[k]); sizes.push_back(i->sizes[k]); csizes.push_back(i->csizes[k]); }
    for (uint32_t k = 0; k < i->n_toc; ++k) toc.push_back({i->toc[k].label, i->toc[k].spine, i->toc[k].frag, i->toc[k].level});
    for (uint32_t k = 0; k < i->n_font_files; ++k) fontFiles.push_back(i->font_files[k]);
    return true;
}

bool Epub::read(const std::string& name, std::string& out) {
    if (!h_) return false;
    EpubrBytes b{};
    if (!A(api_)->read(h_, name.c_str(), &b)) return false;
    out.assign((const char*)b.data, b.size);
    A(api_)->free_bytes(&b);
    return true;
}

bool Epub::readFont(const std::string& path, std::string& out, std::string& err) {
    if (!h_) { err = "no book is open"; return false; }
    EpubrBytes b{};
    char e[512] = "";
    if (!A(api_)->read_font(h_, path.c_str(), &b, e, sizeof e)) { err = e; return false; }
    out.assign((const char*)b.data, b.size);
    A(api_)->free_bytes(&b);
    return true;
}

std::string Epub::findFont(const std::string& path) const {
    if (!h_) return "";
    return plat::text([&](char* o, size_t c) { return A(api_)->find_font(h_, path.c_str(), o, c); });
}

namespace {
struct Hooks { const DocEnv* env; };
void faceCb(void* u, const EpubrFontFace* f) {
    const DocEnv* env = ((Hooks*)u)->env;
    if (!env->fontFace) return;
    FontFaceDecl d;
    d.family = f->family ? f->family : ""; d.wlo = f->wlo; d.whi = f->whi; d.italic = f->italic != 0;
    for (uint32_t i = 0; i < f->n_src; ++i) {
        FontSrc s;
        s.path = f->src[i].path ? f->src[i].path : ""; s.format = f->src[i].format ? f->src[i].format : "";
        if (f->src[i].bytes && f->src[i].n_bytes) s.bytes.assign((const char*)f->src[i].bytes, f->src[i].n_bytes);
        s.isData = f->src[i].is_data != 0;
        d.src.push_back(std::move(s));
    }
    env->fontFace(d);
}
int32_t familyCb(void* u, const char* name) {
    const DocEnv* env = ((Hooks*)u)->env;
    return env->fontFamily ? env->fontFamily(name ? name : "") : 0;
}
void fallbackCb(void* u, const char* list) {
    const DocEnv* env = ((Hooks*)u)->env;
    if (env->fontFallback) env->fontFallback(list ? list : "");
}
}  // namespace

bool Epub::loadChapter(int idx, const DocEnv& env, Chapter& out, std::string& err) {
    if (!h_) { err = "no book is open"; return false; }
    Hooks hooks{&env};
    EpubrChapterOptions o{};
    o.struct_size = sizeof o;
    o.use_book_css = env.useBookCss ? 1 : 0;
    o.user = &hooks;
    o.font_face = faceCb; o.font_family = familyCb; o.font_fallback = fallbackCb;
    char e[512] = "";
    const EpubrChapterC* c = A(api_)->load_chapter(h_, idx, &o, e, sizeof e);
    if (!c) { err = e; return false; }
    unflatten(*c, out);
    A(api_)->free_chapter(c);
    return true;
}
