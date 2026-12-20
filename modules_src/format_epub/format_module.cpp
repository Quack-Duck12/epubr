// Format module for EPUB books behind the C interface of mod_format.h.
#include <memory>
#include <mutex>
#include <unordered_map>

#include "../common/strout.h"
#include "chapter_flat.h"
#include "doc.h"
#include "epub_impl.h"
#include "epubr/mod_format.h"
#include "epubr/module_support.h"
#include "log.h"

using strout::err;
using strout::put;

namespace {

struct BookH {
    EpubBook book;
    CssCachePtr css;                       // parsed stylesheets, shared by the chapters of this book
    EpubrBookInfo info{};
    std::vector<const char*> authors, spine, fontFiles;
    std::vector<EpubrTocEntry> toc;
};

std::mutex g_mu;
std::unordered_map<const EpubrChapterC*, std::unique_ptr<FlatChapter>> g_chapters;

void* f_open(const char* path, int metaOnly, char* e, size_t ecap, char* detail, size_t dcap) {
    auto h = std::make_unique<BookH>();
    std::string er;
    bool ok = false;
    try { ok = h->book.load(path ? path : "", er, metaOnly != 0); }
    catch (const std::exception& ex) { er = std::string("exception while reading the book: ") + ex.what(); }
    catch (...) { er = "exception while reading the book"; }
    if (!ok) { err(er, e, ecap); err(h->book.detail, detail, dcap); return nullptr; }
    EpubBook& b = h->book;
    for (auto& a : b.authors) h->authors.push_back(a.c_str());
    for (auto& s : b.spine) h->spine.push_back(s.c_str());
    for (auto& f : b.fontFiles) h->fontFiles.push_back(f.c_str());
    for (auto& t : b.toc) h->toc.push_back({t.label.c_str(), t.spine, t.frag.c_str(), t.level});
    EpubrBookInfo& i = h->info;
    i.struct_size = sizeof i;
    i.title = b.title.c_str(); i.author = b.author.c_str(); i.publisher = b.publisher.c_str(); i.language = b.language.c_str();
    i.cover_path = b.coverPath.c_str(); i.series = b.series.c_str(); i.series_no = b.seriesNo;
    i.authors = h->authors.data(); i.n_authors = (uint32_t)h->authors.size();
    i.spine = h->spine.data(); i.n_spine = (uint32_t)h->spine.size();
    i.sizes = b.sizes.data(); i.csizes = b.csizes.data();
    i.toc = h->toc.data(); i.n_toc = (uint32_t)h->toc.size();
    i.font_files = h->fontFiles.data(); i.n_font_files = (uint32_t)h->fontFiles.size();
    return h.release();
}
void f_close(void* b) { delete (BookH*)b; }
const EpubrBookInfo* f_info(void* b) { return b ? &((BookH*)b)->info : nullptr; }

int giveBytes(std::string&& data, EpubrBytes* out) {
    auto* s = new std::string(std::move(data));
    out->data = (const uint8_t*)s->data(); out->size = s->size(); out->priv = s;
    return 1;
}
int f_read(void* b, const char* name, EpubrBytes* out) {
    std::string data;
    try { if (!((BookH*)b)->book.read(name ? name : "", data)) return 0; } catch (...) { return 0; }
    return giveBytes(std::move(data), out);
}
int f_readFont(void* b, const char* path, EpubrBytes* out, char* e, size_t ecap) {
    std::string data, er;
    bool ok = false;
    try { ok = ((BookH*)b)->book.readFont(path ? path : "", data, er); } catch (...) { er = "exception while reading the font"; }
    if (!ok) { err(er, e, ecap); return 0; }
    return giveBytes(std::move(data), out);
}
void f_freeBytes(EpubrBytes* o) { if (o) { delete (std::string*)o->priv; o->priv = nullptr; o->data = nullptr; o->size = 0; } }
size_t f_findFont(void* b, const char* path, char* out, size_t cap) { return put(((BookH*)b)->book.findFont(path ? path : ""), out, cap); }

const EpubrChapterC* f_loadChapter(void* bh, int32_t idx, const EpubrChapterOptions* opts, char* e, size_t ecap) {
    BookH* h = (BookH*)bh;
    EpubBook& book = h->book;
    if (idx < 0 || idx >= (int)book.spine.size()) { err("chapter index out of range", e, ecap); return nullptr; }
    try {
        std::string html;
        if (!book.read(book.spine[idx], html)) { err("cannot read " + book.spine[idx], e, ecap); return nullptr; }
        if (!h->css) h->css = makeCssCache();
        DocEnv env;
        env.read = [&book](const std::string& p, std::string& out) { return book.read(p, out); };
        env.css = h->css.get();
        env.useBookCss = !opts || opts->use_book_css != 0;
        if (opts && opts->font_face) {
            env.fontFace = [opts](const FontFaceDecl& d) {
                std::vector<EpubrFontSrc> src;
                for (auto& s : d.src) src.push_back({s.path.c_str(), s.format.c_str(), (const uint8_t*)s.bytes.data(), s.bytes.size(), s.isData ? 1 : 0});
                EpubrFontFace f{d.family.c_str(), d.wlo, d.whi, d.italic ? 1 : 0, src.data(), (uint32_t)src.size()};
                opts->font_face(opts->user, &f);
            };
        }
        if (opts && opts->font_family) env.fontFamily = [opts](const std::string& n) { return (int)opts->font_family(opts->user, n.c_str()); };
        if (opts && opts->font_fallback) env.fontFallback = [opts](const std::string& l) { opts->font_fallback(opts->user, l.c_str()); };
        size_t sl = book.spine[idx].rfind('/');
        Chapter ch;
        parseChapter(html, sl == std::string::npos ? "" : book.spine[idx].substr(0, sl), ch, env);
        auto fc = std::make_unique<FlatChapter>();
        fc->build(ch);
        const EpubrChapterC* v = fc->view();
        std::lock_guard<std::mutex> lk(g_mu);
        g_chapters[v] = std::move(fc);
        return v;
    } catch (const std::exception& ex) { err(std::string("exception while reading the chapter: ") + ex.what(), e, ecap); }
    catch (...) { err("exception while reading the chapter", e, ecap); }
    return nullptr;
}
void f_freeChapter(const EpubrChapterC* c) {
    std::lock_guard<std::mutex> lk(g_mu);
    g_chapters.erase(c);
}

const EpubrFormatApi API = {sizeof(EpubrFormatApi), ".epub", f_open, f_close, f_info, f_read, f_readFont, f_findFont, f_loadChapter, f_freeChapter, f_freeBytes};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "format_epub", EPUBR_KIND_FORMAT, EPUBR_VERSION, &API, nullptr};

}  // namespace

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(format_epub)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
