// The module interfaces: descriptors, the platform, the search modules, the store, the format and the layout module.
// Runs with every module built in. Usage: test_modules <fixture dir with fonts-idpf-obfuscated.epub>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include "chapter_flat.h"
#include "db.h"
#include "epub.h"
#include "locations.h"
#include "log.h"
#include "modules.h"
#include "pathutil.h"
#include "platform.h"
#include "testos.h"

namespace fs = std::filesystem;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("  FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)

static std::string url(const EpubrSearchApi* s, const char* term) {
    return plat::text([&](char* o, size_t c) { return s->build_url(term, o, c); });
}

int main(int argc, char** argv) {
    setenv("EPUBR_PLATFORM", "null", 1);              // no dialogs, no browser, a fixed clock
    setenv("EPUBR_TEST_CONFIG", (testTmp() + "/epubr-modules-test").c_str(), 1);
    std::string fx = argc > 1 ? argv[1] : "tests/v14/generated/books";
    std::string f;
    if (!modules::loadPlatform(f) || !modules::loadRest(f)) { printf("load failed: %s\n", f.c_str()); return 1; }
    elog::init((testTmp() + "/epubr-modules-test"));

    printf("[1] descriptors\n");
    CHECK(modules::list().size() >= 6);
    bool kinds[5] = {};
    for (auto& m : modules::list()) {
        CHECK(m.info->abi_major == EPUBR_ABI_MAJOR);
        CHECK(m.info->struct_size >= sizeof(EpubrModuleInfo));
        CHECK(m.info->name && m.info->kind && m.info->api);
        CHECK(*(const uint32_t*)m.info->api >= 8);            // every vtable starts with its own size
        CHECK(m.build == EPUBR_VERSION);
        if (m.kind == "platform") kinds[0] = true; else if (m.kind == "store") kinds[1] = true; else if (m.kind == "format") kinds[2] = true;
        else if (m.kind == "layout") kinds[3] = true; else if (m.kind == "search") kinds[4] = true;
    }
    for (bool k : kinds) CHECK(k);
    CHECK(std::string(plat::api()->os_name) == "Test");

    printf("[2] null platform\n");
    char out[256], err[64];
    CHECK(plat::api()->pick(EPUBR_PICK_EPUB, out, sizeof out, err, sizeof err) == 0);
    CHECK(plat::api()->open_url("https://example.org/", err, sizeof err) == 1);
    CHECK(pu::key("/a/b") == "/a/b");
    CHECK(pu::validUtf8("caf\xC3\xA9") && !pu::validUtf8("caf\xE9"));
    CHECK(plat::configDir() == (testTmp() + "/epubr-modules-test"));
    CHECK(plat::localTm(0).tm_hour == 12);

    printf("[3] search modules\n");
    const EpubrSearchApi *eco = nullptr, *wik = nullptr, *goo = nullptr;
    for (auto s : modules::searchProviders()) { if (!strcmp(s->id, "ecosia")) eco = s; if (!strcmp(s->id, "wiktionary")) wik = s; if (!strcmp(s->id, "google")) goo = s; }
    CHECK(eco && wik && goo);       // all three search folders under modules_src/ were found and built in
    if (goo) {
        CHECK(url(goo, "serendipity") == "https://www.google.com/search?q=define+serendipity");   // one "define", not two
        CHECK(url(goo, "one two three four five") == "https://www.google.com/search?q=one+two+three+four+five");
    }
    if (eco && wik) {
        CHECK(url(eco, "serendipity") == "https://www.ecosia.org/search?q=define+serendipity");
        CHECK(url(eco, "one two three four") == "https://www.ecosia.org/search?q=define+one+two+three+four");
        CHECK(url(eco, "one two three four five") == "https://www.ecosia.org/search?q=one+two+three+four+five");   // long text: searched as it is
        CHECK(url(eco, "caf\xC3\xA9 & co") == "https://www.ecosia.org/search?q=define+caf%C3%A9+%26+co");
        CHECK(url(eco, "").empty());
        CHECK(url(wik, "serendipity") == "https://en.wiktionary.org/wiki/Special:Search?go=Go&search=serendipity");
        char tiny[8];
        CHECK(eco->build_url("serendipity", tiny, sizeof tiny) > sizeof tiny);        // too small: the length it needs comes back
        modules::setSetting("search.provider", "wiktionary");
        CHECK(modules::search() == wik);
        modules::setSetting("search.provider", "nosuchsite");
        CHECK(modules::search() == modules::searchProviders().front());
    }

    printf("[4] store\n");
    {
        std::string dbp = (testTmp() + "/epubr-modules-test/lib.db"), e;
        fs::remove(dbp);
        CHECK(db::open(dbp, e));
        CHECK(db::isOpen() && db::path() == dbp);
        Recent r;
        r.path = "/books/a.epub"; r.title = "A \xC3\xA9"; r.authors = {"X", "Y"}; r.cat = "Fantasy"; r.tags = "one, two"; r.series = "S.T"; r.seriesNo = 2.5f;
        r.chap = 3; r.frac = 0.25f; r.added = 1000; r.last = 2000; r.totalChapters = 12;
        r.hash = std::string(32, '\x07'); r.fsize = 123; r.fmtime = 456;
        CHECK(db::saveBook(r, e));
        CHECK(r.dbId > 0);
        {
            db::Tx tx;
            Recent q; q.path = "/books/b.epub"; q.title = "B";
            CHECK(db::saveBook(q, e));
            tx.fail();                                   // rolls back
        }
        CHECK(db::countBooks() == 1);
        Mark m; m.path = r.path; m.chap = 1; m.frac = 0.5f; m.label = "here"; m.bookId = r.dbId;
        CHECK(db::saveMarks({m}));
        CHECK(db::saveIgnored({"/x/y.epub"}));
        CHECK(db::saveSettings({{"k", "v"}}));
        std::vector<long long> ids = db::findIdsByHash(r.hash);
        CHECK(ids.size() == 1 && ids[0] == r.dbId);
        CHECK(db::explainHashLookup().find("idx_books_epub_hash") != std::string::npos);
        db::Loaded L;
        CHECK(db::loadAll(L, e));
        CHECK(L.books.size() == 1);
        if (L.books.size() == 1) {
            const Recent& b = L.books[0];
            CHECK(b.title == "A \xC3\xA9" && b.authors.size() == 2 && b.authors[1] == "Y" && b.cat == "Fantasy" && b.series == "S.T");
            CHECK(b.seriesNo == 2.5f && b.chap == 3 && b.totalChapters == 12 && b.hash == r.hash && b.fsize == 123);
        }
        CHECK(L.marks.size() == 1 && L.marks[0].label == "here" && L.marks[0].path == r.path);
        CHECK(L.ignored.size() == 1 && L.settings["k"] == "v");
        CHECK(db::removeBook(r) && r.dbId == 0);
        CHECK(db::countBooks() == 0);
        db::close();
        CHECK(!db::isOpen());
    }

    printf("[5] format module and the flat chapter\n");
    {
        Epub ep;
        std::string e;
        CHECK(ep.load((fx + "/fonts-idpf-obfuscated.epub").c_str(), e));
        CHECK(!ep.title.empty() && !ep.spine.empty() && ep.sizes.size() == ep.spine.size() && ep.csizes.size() == ep.spine.size());
        std::string data;
        CHECK(ep.read(ep.spine[0], data) && !data.empty());
        CHECK(!ep.read("no/such/file.xhtml", data));
        Chapter ch;
        DocEnv env;
        CHECK(ep.loadChapter(0, env, ch, e));
        CHECK(!ch.blocks.empty());
        FlatChapter fc;
        fc.build(ch);
        Chapter back;
        unflatten(*fc.view(), back);
        bool same = back.blocks.size() == ch.blocks.size() && back.links == ch.links && back.anchors == ch.anchors;
        for (size_t i = 0; same && i < ch.blocks.size(); ++i) {
            const Block &a = ch.blocks[i], &b = back.blocks[i];
            same = a.kind == b.kind && a.img == b.img && a.runs.size() == b.runs.size() && a.leftEm == b.leftEm && a.scale == b.scale;
            for (size_t k = 0; same && k < a.runs.size(); ++k) same = a.runs[k].text == b.runs[k].text && a.runs[k].st == b.runs[k].st && a.runs[k].link == b.runs[k].link;
        }
        CHECK(same);
        CHECK(!ep.loadChapter(999, env, ch, e));
        Epub bad;
        CHECK(!bad.load((fx + "/does-not-exist.epub").c_str(), e) && !e.empty());
        CHECK(!bad.load((testTmp() + "/readme.txt").c_str(), e));          // no format module for this extension
    }

    printf("[6] layout module\n");
    {
        Chapter ch;
        Block b;
        b.kind = Block::Para;
        for (int i = 0; i < 6; ++i) { Run r; r.text = "alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron "; r.scale = 1; b.runs.push_back(r); }
        ch.blocks.push_back(b);
        FlatChapter fc;
        fc.build(ch);
        struct M { static float adv(void*, int, int, uint32_t, int) { return 8; }
                   static float w(void*, const char*, size_t n, int, int, int) { return 8.0f * n; }
                   static float a(void*, int, int px, int) { return px * 0.8f; }
                   static float d(void*, int, int px, int) { return px * 0.2f; }
                   static int img(void*, const char*, int*, int*) { return 0; } };
        EpubrMeasure m{nullptr, M::adv, M::w, M::a, M::d, M::img};
        EpubrLayoutParams p{};
        p.struct_size = sizeof p; p.width = 400; p.px = 16; p.spacing = 1.5f; p.max_img_h = 500; p.img_cap = 400; p.pad_top = 10; p.pad_bottom = 10;
        const EpubrLayoutC* l = modules::layout()->layout(fc.view(), &p, &m);
        CHECK(l != nullptr);
        if (l) {
            CHECK(l->n_lines >= 3 && l->n_words >= 40 && l->height > 20);
            Layout L;
            unflatten(*l, L);
            CHECK(L.lines.size() == l->n_lines && L.words.size() == l->n_words);
            bool fits = true;
            for (auto& w : L.words) if (w.x + 8.0f * w.len > 400.5f && w.x > 1) fits = false;     // no word runs past the column
            CHECK(fits);
            modules::layout()->free_layout(l);
        }
        CHECK(modules::layout()->layout(nullptr, &p, &m) == nullptr);
    }

    printf("[7] where files are looked for (the program's folder first, then per-user, then system)\n");
    {
        std::string base = (testTmp() + "/epubr-loc-test");
        fs::remove_all(base);
        fs::create_directories(base + "/ovr/themes");
        fs::create_directories(base + "/xdg/epubr/themes");
        setenv("EPUBR_RESOURCE_DIR", (base + "/ovr").c_str(), 1);
        setenv("XDG_DATA_HOME", (base + "/xdg").c_str(), 1);
#ifdef _WIN32
        setenv("LOCALAPPDATA", (base + "/xdg").c_str(), 1);        // where Windows keeps per-user data
#endif
        auto d = loc::resourceDirs("themes");
        CHECK(d.size() >= 2);
        if (d.size() >= 2) {
            CHECK(d[0].origin == "override" && d[0].path == base + "/ovr/themes");
            size_t user = d.size(), last_local = 0;
            for (size_t i = 0; i < d.size(); ++i) { if (d[i].origin == "user") user = i; if (d[i].origin == "local") last_local = i; }
            CHECK(user < d.size() && d[user].path == base + "/xdg/epubr/themes");
            CHECK(last_local < user);                                    // anything beside the program beats the per-user install
        }
        CHECK(loc::resourceDirs("no-such-folder").empty());              // only folders that exist are returned
        setenv("EPUBR_MODULE_DIR", (base + "/mods").c_str(), 1);
        auto m = loc::moduleDirs();
        CHECK(m.size() >= 5 && m[0].origin == "override" && m[1].origin == "local" && m[2].origin == "local" && m[3].origin == "user");   // program folder, then modules/
        CHECK(m.back().origin == "system");
        unsetenv("EPUBR_RESOURCE_DIR"); unsetenv("EPUBR_MODULE_DIR");
    }

    printf(fails ? "%d FAILED\n" : "all module tests passed\n", fails);
    return fails ? 1 : 0;
}
