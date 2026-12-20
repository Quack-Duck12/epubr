// Store module: the library database behind the C interface of mod_store.h.
#include <cstring>
#include <string>
#include <vector>

#include "../common/strout.h"
#include "epubr/mod_store.h"
#include "epubr/module_support.h"
#include "store_db.h"

using strout::err;
using strout::put;

namespace {

Recent toRecent(const EpubrStoreBook& b) {
    Recent r;
    r.path = b.path ? b.path : "";
    r.title = b.title ? b.title : "";
    r.chap = b.chap; r.frac = b.frac; r.prog = b.prog;
    for (uint32_t i = 0; i < b.n_authors; ++i) r.authors.push_back(b.authors[i] ? b.authors[i] : "");
    r.cat = b.cat ? b.cat : ""; r.tags = b.tags ? b.tags : ""; r.series = b.series ? b.series : "";
    r.seriesNo = b.series_no;
    r.last = b.last; r.added = b.added;
    r.totalPages = b.total_pages; r.lastPage = b.last_page;
    r.dbId = b.db_id;
    if (b.hash && b.hash_len) r.hash.assign((const char*)b.hash, b.hash_len);
    r.fsize = b.fsize; r.fmtime = b.fmtime;
    r.totalChapters = b.total_chapters;
    return r;
}

struct Data {
    store::Loaded src;
    std::vector<EpubrStoreBook> books;
    std::vector<std::vector<const char*>> authors;
    std::vector<EpubrStoreMark> marks;
    std::vector<const char*> ignored;
    std::vector<EpubrStoreKV> kv;
};
struct Holder {   // standard layout: a pointer to out is a pointer to the Holder
    EpubrStoreLoaded out;
    Data* d;
};

int s_open(const char* path, char* e, size_t ecap) {
    std::string er;
    if (store::open(path ? path : "", er)) return 1;
    err(er, e, ecap);
    return 0;
}
void s_close() { store::close(); }
int s_isOpen() { return store::isOpen() ? 1 : 0; }
size_t s_path(char* out, size_t cap) { return put(store::path(), out, cap); }

const EpubrStoreLoaded* s_loadAll(char* e, size_t ecap) {
    auto* h = new Data;
    std::string er;
    try {
        if (!store::loadAll(h->src, er)) { err(er, e, ecap); delete h; return nullptr; }
    } catch (const std::exception& ex) { err(std::string("exception: ") + ex.what(), e, ecap); delete h; return nullptr; }
    h->authors.resize(h->src.books.size());
    for (size_t i = 0; i < h->src.books.size(); ++i) {
        const Recent& r = h->src.books[i];
        for (auto& a : r.authors) h->authors[i].push_back(a.c_str());
        EpubrStoreBook b{};
        b.path = r.path.c_str(); b.title = r.title.c_str();
        b.chap = r.chap; b.frac = r.frac; b.prog = r.prog;
        b.authors = h->authors[i].data(); b.n_authors = (uint32_t)h->authors[i].size();
        b.cat = r.cat.c_str(); b.tags = r.tags.c_str(); b.series = r.series.c_str(); b.series_no = r.seriesNo;
        b.last = r.last; b.added = r.added; b.total_pages = r.totalPages; b.last_page = r.lastPage;
        b.db_id = r.dbId;
        b.hash = r.hash.size() == 32 ? (const uint8_t*)r.hash.data() : nullptr; b.hash_len = r.hash.size() == 32 ? 32 : 0;
        b.fsize = r.fsize; b.fmtime = r.fmtime; b.total_chapters = r.totalChapters;
        h->books.push_back(b);
    }
    for (auto& m : h->src.marks) {
        EpubrStoreMark x{};
        x.path = m.path.c_str(); x.chap = m.chap; x.frac = m.frac; x.label = m.label.c_str(); x.page = m.page; x.book_id = m.bookId;
        h->marks.push_back(x);
    }
    for (auto& p : h->src.ignored) h->ignored.push_back(p.c_str());
    for (auto& kv : h->src.settings) h->kv.push_back({kv.first.c_str(), kv.second.c_str()});
    auto* ho = new Holder;
    ho->d = h;
    ho->out = {h->books.data(), (uint32_t)h->books.size(), h->marks.data(), (uint32_t)h->marks.size(), h->ignored.data(), (uint32_t)h->ignored.size(), h->kv.data(), (uint32_t)h->kv.size()};
    return &ho->out;
}
void s_freeLoaded(const EpubrStoreLoaded* l) { if (!l) return; auto* ho = (Holder*)l; delete ho->d; delete ho; }

void* s_txBegin() { return new store::Tx(); }
void s_txFail(void* t) { if (t) ((store::Tx*)t)->fail(); }
void s_txEnd(void* t) { delete (store::Tx*)t; }

int s_saveBook(EpubrStoreBook* b, char* e, size_t ecap) {
    Recent r = toRecent(*b);
    std::string er;
    bool ok = store::saveBook(r, er);
    b->db_id = r.dbId;
    if (!ok) err(er, e, ecap);
    return ok ? 1 : 0;
}
int s_removeBook(EpubrStoreBook* b) {
    Recent r = toRecent(*b);
    bool ok = store::removeBook(r);
    b->db_id = r.dbId;
    return ok ? 1 : 0;
}
int s_saveMarks(const EpubrStoreMark* m, uint32_t n) {
    std::vector<Mark> v;
    for (uint32_t i = 0; i < n; ++i) {
        Mark x;
        x.path = m[i].path ? m[i].path : ""; x.chap = m[i].chap; x.frac = m[i].frac; x.label = m[i].label ? m[i].label : ""; x.page = m[i].page; x.bookId = m[i].book_id;
        v.push_back(x);
    }
    return store::saveMarks(v) ? 1 : 0;
}
int s_saveIgnored(const char* const* p, uint32_t n) {
    std::vector<std::string> v;
    for (uint32_t i = 0; i < n; ++i) v.push_back(p[i] ? p[i] : "");
    return store::saveIgnored(v) ? 1 : 0;
}
int s_saveSettings(const EpubrStoreKV* kv, uint32_t n) {
    std::map<std::string, std::string> m;
    for (uint32_t i = 0; i < n; ++i) m[kv[i].key ? kv[i].key : ""] = kv[i].value ? kv[i].value : "";
    return store::saveSettings(m) ? 1 : 0;
}
int s_clear() { return store::clearLibrary() ? 1 : 0; }
void s_prune() { store::pruneOrphans(); }
int s_export(const char* path, char* e, size_t ecap) {
    std::string er;
    if (store::exportTo(path ? path : "", er)) return 1;
    err(er, e, ecap);
    return 0;
}
int s_isLibraryFile(const char* path) { return store::isLibraryFile(path ? path : "") ? 1 : 0; }
int64_t s_count() { return store::countBooks(); }
size_t s_findIds(const uint8_t* digest, uint32_t len, int64_t* out, size_t cap) {
    std::vector<long long> ids = store::findIdsByHash(std::string((const char*)digest, len));
    for (size_t i = 0; i < ids.size() && i < cap; ++i) out[i] = ids[i];
    return ids.size();
}
size_t s_explain(char* out, size_t cap) { return put(store::explainHashLookup(), out, cap); }

const EpubrStoreApi API = {sizeof(EpubrStoreApi), s_open, s_close, s_isOpen, s_path, s_loadAll, s_freeLoaded, s_txBegin, s_txFail, s_txEnd,
                           s_saveBook, s_removeBook, s_saveMarks, s_saveIgnored, s_saveSettings, s_clear, s_prune, s_export, s_isLibraryFile,
                           s_count, s_findIds, s_explain};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "store_sqlite", EPUBR_KIND_STORE, EPUBR_VERSION, &API, nullptr};

}  // namespace

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(store_sqlite)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
