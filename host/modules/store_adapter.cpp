// db.h implemented over the store module: the same functions as before, now calling the module's C interface.
#include "db.h"

#include <cstring>

#include "modules.h"

namespace db {
namespace {
const EpubrStoreApi* S() { return modules::store(); }
std::string g_path;

EpubrStoreBook flat(const Recent& r, std::vector<const char*>& authors) {
    authors.clear();
    for (auto& a : r.authors) authors.push_back(a.c_str());
    EpubrStoreBook b{};
    b.path = r.path.c_str(); b.title = r.title.c_str();
    b.chap = r.chap; b.frac = r.frac; b.prog = r.prog;
    b.authors = authors.data(); b.n_authors = (uint32_t)authors.size();
    b.cat = r.cat.c_str(); b.tags = r.tags.c_str(); b.series = r.series.c_str(); b.series_no = r.seriesNo;
    b.last = r.last; b.added = r.added; b.total_pages = r.totalPages; b.last_page = r.lastPage;
    b.db_id = r.dbId;
    b.hash = r.hash.size() == 32 ? (const uint8_t*)r.hash.data() : nullptr; b.hash_len = r.hash.size() == 32 ? 32 : 0;
    b.fsize = r.fsize; b.fmtime = r.fmtime; b.total_chapters = r.totalChapters;
    return b;
}
}  // namespace

bool open(const std::string& pathUtf8, std::string& err) {
    char e[1024] = "";
    bool ok = S()->open(pathUtf8.c_str(), e, sizeof e) != 0;
    if (ok) g_path = pathUtf8; else err = e;
    return ok;
}
void close() { S()->close(); g_path.clear(); }
bool isOpen() { return S()->is_open() != 0; }
const std::string& path() { return g_path; }

bool loadAll(Loaded& out, std::string& err) {
    char e[1024] = "";
    const EpubrStoreLoaded* l = S()->load_all(e, sizeof e);
    if (!l) { err = e; return false; }
    out = Loaded();
    for (uint32_t i = 0; i < l->n_books; ++i) {
        const EpubrStoreBook& b = l->books[i];
        Recent r;
        r.path = b.path; r.title = b.title; r.chap = b.chap; r.frac = b.frac; r.prog = b.prog;
        for (uint32_t k = 0; k < b.n_authors; ++k) r.authors.push_back(b.authors[k]);
        r.cat = b.cat; r.tags = b.tags; r.series = b.series; r.seriesNo = b.series_no;
        r.last = b.last; r.added = b.added; r.totalPages = b.total_pages; r.lastPage = b.last_page;
        r.dbId = b.db_id;
        if (b.hash && b.hash_len == 32) r.hash.assign((const char*)b.hash, 32);
        r.fsize = b.fsize; r.fmtime = b.fmtime; r.totalChapters = b.total_chapters;
        out.books.push_back(std::move(r));
    }
    for (uint32_t i = 0; i < l->n_marks; ++i) {
        const EpubrStoreMark& m = l->marks[i];
        Mark x;
        x.path = m.path; x.chap = m.chap; x.frac = m.frac; x.label = m.label; x.page = m.page; x.bookId = m.book_id;
        out.marks.push_back(std::move(x));
    }
    for (uint32_t i = 0; i < l->n_ignored; ++i) out.ignored.push_back(l->ignored[i]);
    for (uint32_t i = 0; i < l->n_settings; ++i) out.settings[l->settings[i].key] = l->settings[i].value;
    S()->free_loaded(l);
    return true;
}

Tx::Tx() : owner(true), h(S()->tx_begin()) {}
Tx::~Tx() { S()->tx_end(h); }
void Tx::fail() { failed = true; S()->tx_fail(h); }

bool saveBook(Recent& b, std::string& err) {
    std::vector<const char*> au;
    EpubrStoreBook f = flat(b, au);
    char e[1024] = "";
    bool ok = S()->save_book(&f, e, sizeof e) != 0;
    b.dbId = f.db_id;
    if (!ok) err = e;
    return ok;
}
bool removeBook(Recent& b) {
    std::vector<const char*> au;
    EpubrStoreBook f = flat(b, au);
    bool ok = S()->remove_book(&f) != 0;
    b.dbId = f.db_id;
    return ok;
}
bool saveMarks(const std::vector<Mark>& marks) {
    std::vector<EpubrStoreMark> v;
    for (auto& m : marks) { EpubrStoreMark x{}; x.path = m.path.c_str(); x.chap = m.chap; x.frac = m.frac; x.label = m.label.c_str(); x.page = m.page; x.book_id = m.bookId; v.push_back(x); }
    return S()->save_marks(v.data(), (uint32_t)v.size()) != 0;
}
bool saveIgnored(const std::vector<std::string>& paths) {
    std::vector<const char*> v;
    for (auto& p : paths) v.push_back(p.c_str());
    return S()->save_ignored(v.data(), (uint32_t)v.size()) != 0;
}
bool saveSettings(const std::map<std::string, std::string>& kv) {
    std::vector<EpubrStoreKV> v;
    for (auto& p : kv) v.push_back({p.first.c_str(), p.second.c_str()});
    return S()->save_settings(v.data(), (uint32_t)v.size()) != 0;
}
bool clearLibrary() { return S()->clear_library() != 0; }
void pruneOrphans() { S()->prune_orphans(); }
bool exportTo(const std::string& pathUtf8, std::string& err) {
    char e[1024] = "";
    bool ok = S()->export_to(pathUtf8.c_str(), e, sizeof e) != 0;
    if (!ok) err = e;
    return ok;
}
bool isLibraryFile(const std::string& pathUtf8) { return S()->is_library_file(pathUtf8.c_str()) != 0; }
long long countBooks() { return S()->count_books(); }
std::vector<long long> findIdsByHash(const std::string& digest) {
    int64_t ids[64];
    size_t n = S()->find_ids_by_hash((const uint8_t*)digest.data(), (uint32_t)digest.size(), ids, 64);
    std::vector<long long> v;
    for (size_t i = 0; i < n && i < 64; ++i) v.push_back(ids[i]);
    return v;
}
std::string explainHashLookup() {
    char b[4096];
    size_t n = S()->explain_hash_lookup(b, sizeof b);
    return std::string(b, n < sizeof b ? n : sizeof b - 1);
}

}  // namespace db
