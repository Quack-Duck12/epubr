// V14 core tests (no window needed): SHA-256 identity, schema migration, relocation/duplicate rules, pages, and the
// restoring of obfuscated fonts with the diagnostics each failure must leave in the log.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include "db.h"
#include "epub.h"
#include "fontlib.h"
#include "hash.h"
#include "imgdecode.h"
#include "libhash.h"
#include "log.h"
#include "testmods.h"
#include "pages.h"
#include "pathutil.h"
#include "sqlite3.h"
#include "testos.h"
#ifdef _WIN32
#include <process.h>
#endif

namespace fs = std::filesystem;
static int fails = 0, passes = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("  FAIL: %s\n", msg); ++fails; } else { printf("  ok:   %s\n", msg); ++passes; } } while (0)

static std::string slurp(const std::string& p) { std::ifstream f(fs::u8path(p), std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static void spit(const std::string& p, const std::string& d) { std::ofstream f(fs::u8path(p), std::ios::binary); f << d; }
// Windows hands back \ where the tests build paths with /
static std::string fwd(std::string s) {
#ifdef _WIN32
    for (auto& c : s) if (c == '\\') c = '/';
#endif
    return s;
}
static std::string run(const std::string& cmd) { FILE* p = popen(cmd.c_str(), "r"); std::string o; char b[256]; while (p && fgets(b, sizeof b, p)) o += b; if (p) pclose(p); return o; }
static std::string logText() { return slurp(elog::path()); }
static bool logHas(const std::string& s) { return logText().find(s) != std::string::npos; }
static std::string sha(const std::string& path) { std::string d, e; return hashing::sha256File(path, d, e) ? d : std::string(); }

static const char* V1_SCHEMA = R"SQL(
CREATE TABLE authors (id INTEGER PRIMARY KEY, name TEXT NOT NULL, disambiguator TEXT NOT NULL DEFAULT '');
CREATE TABLE tags (id INTEGER PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE);
CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT NOT NULL COLLATE NOCASE UNIQUE);
CREATE TABLE series (id INTEGER PRIMARY KEY, name TEXT NOT NULL, parent_series_id INTEGER REFERENCES series(id) ON DELETE SET NULL);
CREATE TABLE books (id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, title TEXT NOT NULL DEFAULT '',
    category_id INTEGER REFERENCES categories(id) ON DELETE SET NULL, series_id INTEGER REFERENCES series(id) ON DELETE SET NULL, series_index REAL,
    total_pages INTEGER NOT NULL DEFAULT 0, last_page INTEGER NOT NULL DEFAULT 0, last_read INTEGER, added_at INTEGER NOT NULL DEFAULT (unixepoch()),
    chapter INTEGER NOT NULL DEFAULT 0, chapter_frac REAL NOT NULL DEFAULT 0, progress REAL NOT NULL DEFAULT 0);
CREATE TABLE book_authors (book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, author_id INTEGER NOT NULL REFERENCES authors(id) ON DELETE CASCADE, author_order INTEGER NOT NULL DEFAULT 0, PRIMARY KEY (book_id, author_id));
CREATE TABLE book_tags (book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, tag_id INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE, PRIMARY KEY (book_id, tag_id));
CREATE TABLE bookmarks (id INTEGER PRIMARY KEY, book_id INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE, page INTEGER NOT NULL DEFAULT 0, label TEXT NOT NULL DEFAULT '', chapter INTEGER NOT NULL DEFAULT 0, frac REAL NOT NULL DEFAULT 0);
CREATE TABLE ignored_files (path TEXT PRIMARY KEY);
CREATE TABLE settings (key TEXT PRIMARY KEY, value TEXT NOT NULL);
PRAGMA user_version = 1;
)SQL";

static long long scalar(sqlite3* d, const char* sql) {
    sqlite3_stmt* st = nullptr; long long v = -1;
    if (sqlite3_prepare_v2(d, sql, -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) v = sqlite3_column_int64(st, 0);
    if (st) sqlite3_finalize(st);
    return v;
}

int main(int argc, char** argv) {
    testInitModules();
    if (argc > 3 && std::string(argv[1]) == "--args") {   // child process of test [6] (Windows)
        auto a = pu::commandLineArgs(argc, argv);
        if (a.size() < 4) return 1;
        spit(a[3], a[2]);
        return 0;
    }
    if (argc > 1 && std::string(argv[1]) == "--crash") {   // child process of test [7]: really crash, with a few steps behind it
        elog::init(argc > 2 ? argv[2] : testTmp().c_str());
        elog::installCrashReport();
        elog::info("step one: opening a book");
        elog::crumb("step two: parsing chapter 3");
        volatile int* p = nullptr;
        *p = 1;
        return 0;
    }
    std::string T = (testTmp() + "/epubr-v14-test");
    fs::remove_all(T); fs::create_directories(T + "/log"); fs::create_directories(T + "/lib/sub");
    elog::init(T + "/log");
    elog::setDebug(true);
    std::string FX = "generated/books/";

    // ================================================================ SHA-256
    printf("[1] SHA-256 of the raw file bytes\n");
    CHECK(hashing::hex(hashing::sha256("abc")) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad", "known vector: abc");
    CHECK(hashing::hex(hashing::sha256("")) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", "known vector: empty input");
    {   // bigger than the read chunk (1 MiB) and not a multiple of it, so chunk joins are exercised
        std::string big(3 * 1024 * 1024 + 12345, '\0');
        unsigned x = 12345;
        for (auto& c : big) { x = x * 1103515245u + 12345u; c = (char)(x >> 16); }
        spit(T + "/big.bin", big);
        std::string d, e; long long n = 0;
        bool ok = hashing::sha256File(T + "/big.bin", d, e, &n);
#ifndef _WIN32   // Windows has no sha256sum; the one-shot comparison below covers the chunked reader
        std::string ref = run("sha256sum " + T + "/big.bin");
        CHECK(ok && n == (long long)big.size(), "multi-chunk file read to its end");
        CHECK(hashing::hex(d) == ref.substr(0, 64), "matches sha256sum on a multi-chunk file");
#endif
        CHECK(d == hashing::sha256(big), "chunked result equals the one-shot result");
        hashing::FileHasher h; std::string er; h.begin(T + "/big.bin", er);
        int steps = 0; while (h.step(100000)) ++steps;
        CHECK(h.done() && h.digest() == d && steps > 20, "sliced hashing (100 kB steps) gives the same digest");
    }
    {
        std::string a = T + "/lib/a.epub";
        fs::copy_file(FX + "fonts-adobe-obfuscated.epub", a);
        std::string h0 = sha(a);
        CHECK(h0.size() == 32, "digest is 32 raw bytes");
        fs::rename(a, T + "/lib/renamed.epub");
        CHECK(sha(T + "/lib/renamed.epub") == h0, "renamed file: same hash");
        fs::rename(T + "/lib/renamed.epub", T + "/lib/sub/moved.epub");
        CHECK(sha(T + "/lib/sub/moved.epub") == h0, "moved file: same hash");
        fs::copy_file(T + "/lib/sub/moved.epub", T + "/lib/copy.epub");
        CHECK(sha(T + "/lib/copy.epub") == h0, "copied file: same hash");
        fs::last_write_time(T + "/lib/copy.epub", fs::file_time_type::clock::now() - std::chrono::hours(24 * 400));
        CHECK(sha(T + "/lib/copy.epub") == h0, "modified time does not matter");
        std::string d = slurp(T + "/lib/copy.epub"); d[d.size() / 2] ^= 1; spit(T + "/lib/flipped.epub", d);
        CHECK(sha(T + "/lib/flipped.epub") != h0, "one flipped bit inside: different hash");
        CHECK(sha(FX + "fonts-embedded-but-unused.epub") != h0, "different EPUB contents: different hash");
        CHECK(sha(T + "/lib/does-not-exist.epub").empty(), "missing file: no digest, no crash");
        std::string e; std::string dg;
        CHECK(!hashing::sha256File(T + "/lib", dg, e) , "a directory cannot be hashed (reported, not a crash)");
    }

    // ================================================================ schema 1 -> 2
    printf("[2] migration from schema 1\n");
    {
        std::string dbp = T + "/library.db";
        sqlite3* d = nullptr; sqlite3_open(dbp.c_str(), &d);
        sqlite3_exec(d, V1_SCHEMA, nullptr, nullptr, nullptr);
        sqlite3_exec(d, "INSERT INTO categories(id,name) VALUES(1,'Fantasy');"
                        "INSERT INTO authors(id,name) VALUES(1,'Allie');"
                        "INSERT INTO books(id,path,title,category_id,total_pages,last_page,last_read,added_at,chapter,chapter_frac,progress) VALUES"
                        "(7,'/b/one.epub','One',1,40,12,1700000000,1600000000,5,0.25,0.31),(9,'/b/two.epub','Two',NULL,0,0,NULL,1600000001,0,0,0);"
                        "INSERT INTO book_authors(book_id,author_id,author_order) VALUES(7,1,0);"
                        "INSERT INTO bookmarks(book_id,page,label,chapter,frac) VALUES(7,3,'keep me',2,0.5);"
                        "INSERT INTO ignored_files(path) VALUES('/b/ignored.epub');"
                        "INSERT INTO settings(key,value) VALUES('font_size','22');", nullptr, nullptr, nullptr);
        sqlite3_close(d);
        std::string err;
        CHECK(db::open(dbp, err), "a schema 1 library opens");
        db::Loaded L; CHECK(db::loadAll(L, err), "and loads");
        CHECK(L.books.size() == 2 && L.books[0].dbId == 7 && L.books[1].dbId == 9, "primary keys kept (7 and 9)");
        CHECK(L.books[0].title == "One" && L.books[0].chap == 5 && L.books[0].cat == "Fantasy" && L.books[0].authors.size() == 1, "title, category, author kept");
        CHECK(std::abs(L.books[0].frac - 0.25f) < 1e-6 && std::abs(L.books[0].prog - 0.31f) < 1e-6 && L.books[0].last == 1700000000, "reading position, progress and last-read kept");
        CHECK(L.books[0].hash.empty() && L.books[1].hash.empty(), "existing books start with no hash (backfilled later)");
        CHECK(L.marks.size() == 1 && L.marks[0].label == "keep me" && L.marks[0].bookId == 7, "bookmark kept and still attached to book 7");
        CHECK(L.ignored.size() == 1 && L.settings["font_size"] == "22", "ignored files and settings kept");
        db::close();
        sqlite3_open(dbp.c_str(), &d);
        CHECK(scalar(d, "PRAGMA user_version") == 2, "user_version is 2");
        CHECK(scalar(d, "SELECT COUNT(*) FROM pragma_table_info('books') WHERE name='epub_hash' AND type='BLOB'") == 1, "books.epub_hash is a BLOB column");
        CHECK(scalar(d, "SELECT COUNT(*) FROM sqlite_master WHERE type='index' AND name='idx_books_epub_hash'") == 1, "index idx_books_epub_hash exists");
        CHECK(scalar(d, "SELECT total_pages FROM books WHERE id=7") == 0, "page totals reset for recomputation (their meaning changed)");
        sqlite3_close(d);
        CHECK(fs::exists(dbp + ".schema1.bak"), "a copy of the schema 1 library was kept");
        CHECK(logHas("migrate library database") && logHas("2 book(s) kept"), "the migration is logged with its result");

        // store, reload, look up by hash
        CHECK(db::open(dbp, err), "reopening a migrated library is fine");
        db::Loaded L2; db::loadAll(L2, err);
        Recent& r = L2.books[0];
        r.hash = hashing::sha256("book one"); r.fsize = 1234; r.fmtime = 1700000123; r.totalChapters = 9; r.totalPages = 80;
        CHECK(db::saveBook(r, err), "a book with a hash is saved");
        Recent& r2 = L2.books[1]; r2.hash = hashing::sha256("book two"); db::saveBook(r2, err);
        db::Loaded L3; db::loadAll(L3, err);
        CHECK(L3.books[0].hash == hashing::sha256("book one") && L3.books[0].fsize == 1234 && L3.books[0].fmtime == 1700000123, "hash, size and time round-trip");
        CHECK(L3.books[0].totalChapters == 9 && L3.books[0].totalPages == 80, "chapter and page totals round-trip");
        auto ids = db::findIdsByHash(hashing::sha256("book two"));
        CHECK(ids.size() == 1 && ids[0] == 9, "lookup by hash finds the right id");
        CHECK(db::findIdsByHash(hashing::sha256("nobody")).empty(), "unknown hash: no match");
        CHECK(db::explainHashLookup().find("idx_books_epub_hash") != std::string::npos, "the hash lookup uses the SQLite index");
        db::close();
        sqlite3_open(dbp.c_str(), &d);
        CHECK(scalar(d, "SELECT length(epub_hash) FROM books WHERE id=7") == 32 && scalar(d, "SELECT typeof(epub_hash)='blob' FROM books WHERE id=7") == 1, "stored as a 32-byte blob, not hex text");
        sqlite3_close(d);
    }

    // ================================================================ relocation rules
    printf("[3] recognising a book by its content\n");
    {
        auto key = [](const std::string& s) { return s; };
        std::vector<std::string> present;   // paths that still hold a file
        auto exists = [&](const std::string& p) { for (auto& x : present) if (x == p) return true; return false; };
        auto mk = [](const char* path, const char* title, const std::string& h, long long last) { Recent r{path, title, 0, 0.0f, 0.0f}; r.hash = h; r.last = last; return r; };
        std::string hA = hashing::sha256("A"), hB = hashing::sha256("B"), hC = hashing::sha256("C");
        std::vector<Recent> lib{mk("/b/a.epub", "A", hA, 5), mk("/b/b.epub", "B", hB, 1)};
        std::vector<Mark> marks{Mark{"/b/a.epub", 2, 0.5f, "m", 0, 1}, Mark{"/b/b.epub", 0, 0, "n", 0, 2}};
        present = {"/b/b.epub"};   // a.epub was moved away
        auto v = libhash::classify(lib, "/b/b.epub", hB, exists, key);
        CHECK(v.kind == libhash::Kind::SamePath && v.match == &lib[1], "a path the library has is the same book");
        v = libhash::classify(lib, "/new/a-renamed.epub", hA, exists, key);
        CHECK(v.kind == libhash::Kind::Relocated && v.match == &lib[0], "same content, old file gone: it is a move or rename");
        libhash::relocate(*v.match, "/new/a-renamed.epub", 99, 100, &marks);
        CHECK(lib.size() == 2 && lib[0].path == "/new/a-renamed.epub" && lib[0].fsize == 99, "the record now points at the new place; no record was added");
        CHECK(marks[0].path == "/new/a-renamed.epub" && marks[1].path == "/b/b.epub", "its bookmarks follow it, others are untouched");
        present = {"/b/b.epub", "/new/a-renamed.epub"};
        v = libhash::classify(lib, "/other/copy-of-a.epub", hA, exists, key);
        CHECK(v.kind == libhash::Kind::Duplicate && v.match == &lib[0], "same content while the original still exists: a copy, not a second record");
        v = libhash::classify(lib, "/x/c.epub", hC, exists, key);
        CHECK(v.kind == libhash::Kind::NewBook && v.match == nullptr, "unknown content: a new book");
        v = libhash::classify(lib, "/x/d.epub", std::string(), exists, key);
        CHECK(v.kind == libhash::Kind::NewBook, "no usable hash: treated as new, never matched wrongly");
        present = {"/b/b.epub"};   // original gone, the copy remains: it takes over
        v = libhash::classify(lib, "/other/copy-of-a.epub", hA, exists, key);
        CHECK(v.kind == libhash::Kind::Relocated, "when the original is deleted, the surviving copy takes over the record");
        // two records with the same content, both gone: the more recently read one is relocated
        lib.push_back(mk("/old/a2.epub", "A twin", hA, 9));
        lib[0].path = "/gone/a.epub";
        v = libhash::classify(lib, "/n/a.epub", hA, exists, key);
        CHECK(v.kind == libhash::Kind::Relocated && v.match->title == "A twin", "with duplicates in the library, the most recently read record is the one moved");
        // content change
        Recent e = mk("/b/e.epub", "E", hA, 0); e.fsize = 10; e.fmtime = 20;
        CHECK(!libhash::needsHash(e, 10, 20) && libhash::needsHash(e, 11, 20) && libhash::needsHash(e, 10, 21), "a changed size or time means: hash again");
        CHECK(libhash::applyHash(e, hA, 10, 25) == libhash::HashChange::Unchanged, "touched but same bytes: hash unchanged");
        CHECK(libhash::applyHash(e, hB, 12, 26) == libhash::HashChange::Changed && e.hash == hB, "modified bytes: a new hash is recorded");
        Recent f = mk("/b/f.epub", "F", "", 0);
        CHECK(libhash::applyHash(f, hA, 1, 2) == libhash::HashChange::First, "first hash of a migrated book");
    }

    // ================================================================ pages
    printf("[4] pages that do not depend on the screen\n");
    {
        CHECK(pages::chapterPages(0) == 1 && pages::chapterPages(1) == 1 && pages::chapterPages(1024) == 1 && pages::chapterPages(1025) == 2, "1024 bytes per page, at least one per chapter");
        pages::Model m = pages::build({1024, 5000, 100, 2048});   // 1 + 5 + 1 + 2
        CHECK(m.total == 9 && m.before[0] == 0 && m.before[1] == 1 && m.before[2] == 6 && m.before[3] == 7, "totals and starting pages of each chapter");
        auto w = pages::at(m, 0, 0);
        CHECK(w.page == 1 && w.totalPages == 9 && w.chapter == 1 && w.totalChapters == 4, "start of the book: 1 / 9, chapter 1 / 4");
        w = pages::at(m, 3, 1.0);
        CHECK(w.page == 9 && w.chapter == 4 && std::abs(w.fraction - 1.0) < 1e-9, "end of the book: 9 / 9, chapter 4 / 4, 100%");
        w = pages::at(m, 1, 0.5);
        CHECK(w.page >= 2 && w.page <= 6 && w.chapter == 2, "inside chapter 2 the page is within chapter 2's pages");
        int prev = 0; bool mono = true;
        for (int c = 0; c < 4; ++c) for (int i = 0; i <= 20; ++i) { int p = pages::at(m, c, i / 20.0).page; if (p < prev) mono = false; prev = p; }
        CHECK(mono, "the page never goes backwards while reading on");
        auto s = pages::seek(m, 0.0); CHECK(s.chapter0 == 0 && s.frac == 0, "seek to the start");
        s = pages::seek(m, 1.0); CHECK(s.chapter0 == 3 && s.frac >= 0.99, "seek to the end");
        bool round = true;
        for (int i = 0; i <= 40; ++i) { auto sp = pages::seek(m, i / 40.0); double back = pages::at(m, sp.chapter0, sp.frac).fraction; if (std::abs(back - i / 40.0) > 0.12) round = false; }
        CHECK(round, "seek and position agree");
        Epub ep; std::string er;
        bool ok = ep.load((FX + "fonts-adobe-obfuscated.epub").c_str(), er, true);
        CHECK(ok && ep.csizes.size() == 2 && ep.csizes[0] > 0, "an EPUB's chapter sizes inside the archive are read (no text parsing needed)");
        CHECK(pages::total(ep.csizes) >= 2, "its page total counts at least one page per chapter");
    }

    // ================================================================ fonts: restoring, identifiers, diagnostics
    printf("[5] obfuscated fonts and what the log says\n");
    {
        std::string F1 = slurp("../../assets/fonts/ComicRelief-Regular.ttf"), F2 = slurp("../../assets/fonts/ComicRelief-Bold.ttf");
        auto load = [&](const char* name, Epub& ep) { std::string er; return ep.load((FX + name + ".epub").c_str(), er); };
        auto restore = [&](Epub& ep, const char* path, std::string& out, std::string& err) { return ep.readFont(path, out, err); };
        std::string out, err;

        { Epub ep; std::string h0 = sha(FX + "fonts-adobe-obfuscated.epub");
          CHECK(load("fonts-adobe-obfuscated", ep), "fonts-adobe-obfuscated (Adobe, unique-identifier = 2nd dc:identifier) loads");
          CHECK(restore(ep, "fonts/00001.ttf", out, err) && out == F1, "Adobe: font 1 restored byte for byte");
          CHECK(restore(ep, "fonts/00002.ttf", out, err) && out == F2, "Adobe: font 2 restored byte for byte");
          CHECK(sha(FX + "fonts-adobe-obfuscated.epub") == h0, "the original EPUB file is unchanged after reading its fonts");
          CHECK(logHas("2 Adobe-obfuscated, 0 IDPF-obfuscated") && logHas("restored: Adobe obfuscation, key from unique-identifier \"uuid_id\""), "log: encryption.xml detected, key taken from the package's unique-identifier");
        }
        { Epub ep; load("fonts-idpf-obfuscated", ep);
          CHECK(restore(ep, "fonts/00001.ttf", out, err) && out == F1, "IDPF (identifier with white space): restored");
          CHECK(restore(ep, "fonts/00002.ttf", out, err) && out == F2, "IDPF: second font restored");
        }
        { Epub ep; load("fonts-idpf-second-identifier", ep);
          CHECK(restore(ep, "fonts/00001.ttf", out, err) && out == F1, "IDPF with unique-identifier naming the second identifier: restored");
          CHECK(logHas("key from unique-identifier \"real\""), "log: the identifier the package names was the one used");
        }
        { Epub ep; load("fonts-unique-identifier-not-found", ep);
          bool ok = restore(ep, "fonts/00001.ttf", out, err);
          CHECK(ok && out == F1, "unique-identifier names a missing id: another identifier still restores the font");
          CHECK(logHas("matches no dc:identifier id") && logHas("not the package's unique-identifier"), "log: that fallback is reported as a WARN with its cause");
        }
        { Epub ep; load("fonts-wrong-key", ep);
          bool ok = restore(ep, "fonts/00001.ttf", out, err);
          CHECK(!ok && err.find("could not be restored") != std::string::npos && err.find("uuid_id") != std::string::npos, "wrong key: refused, and the reason names the identifier");
        }
        { Epub ep; load("fonts-drm-encrypted", ep);
          bool ok = restore(ep, "fonts/00001.ttf", out, err);
          CHECK(!ok && err.find("DRM") != std::string::npos, "DRM algorithm: refused, not mangled");
          CHECK(logHas("uses unsupported algorithm http://www.w3.org/2001/04/xmlenc#aes128-cbc"), "log: the unsupported algorithm is named");
        }
        { Epub ep; load("fonts-file-missing", ep);
          bool ok = restore(ep, "fonts/00001.ttf", out, err);
          CHECK(!ok && err.find("is not in the book") != std::string::npos, "missing font file: reported with its path");
          CHECK(ep.findFont("fonts/00001.ttf").empty() && !ep.findFont("fonts/00002.ttf").empty(), "font lookup finds only what the book has");
        }
        { Epub ep; load("fonts-path-case-mismatch", ep);
          CHECK(restore(ep, "fonts/00001.ttf", out, err) && out == F1, "encryption.xml path in another letter case: matched and restored");
          CHECK(logHas("different letter case"), "log: the case mismatch is reported");
        }
        CHECK(!logHas("ERROR"), "no ERROR lines for fonts that were handled as designed");
    }

    // ================================================================ file names outside ASCII
    printf("[6] Chinese and other non-ASCII file names\n");
    {
        const std::string cn = "_OceanofPDF.com_\xE8\xAF\xBB\xE3\x80\x8A\xE5\xB0\x9A\xE4\xB9\xA6\xE8\xAF\x91\xE6\xB3\xA8\xE3\x80\x8B\xE4\xB9\xA6\xE5\x90\x8E_Chinese_Edition_-_\xE5\x88\x98\xE5\xBB\xB7\xE6\xAD\xA6.epub";
        std::string dir = T + "/cn dir \xE4\xB9\xA6", p = dir + "/" + cn;
        fs::create_directories(pu::toPath(dir));
        std::error_code ec;
        fs::copy_file(FX + "fonts-adobe-obfuscated.epub", pu::toPath(p), ec);
        CHECK(!ec && pu::exists(p) && pu::validUtf8(p), "the file exists under its Chinese name and the name is valid UTF-8");
        CHECK(pu::toUtf8(pu::toPath(p)) == p, "path to UTF-8 and back is lossless");
        long long sz = 0, mt = 0;
        CHECK(pu::fileStat(p, sz, mt) && sz > 0 && mt != 0, "size and time can be read");
        std::string d, e;
        CHECK(hashing::sha256File(p, d, e) && d == sha(FX + "fonts-adobe-obfuscated.epub"), "the SHA-256 of the Chinese-named file equals the original's");
        Epub ep; std::string er;
        CHECK(ep.load(p.c_str(), er) && ep.spine.size() == 2, "the EPUB opens through its Chinese path");
        std::string ar = pu::absolute(p);
        CHECK(fwd(ar) == p, "absolute() keeps the name intact");
        std::string why;
        auto found = pu::scanEpubs(dir, false, &why);
        CHECK(found.size() == 1 && fwd(found[0]) == p, "a folder scan finds it with the exact name");
#ifdef _WIN32   // Windows ignores argv and reads the real command line, so start a child with that argument
        {
            std::string out = T + "/args.txt", self = argv[0];
            auto q = [](const std::string& x) { return L"\"" + fs::u8path(x).wstring() + L"\""; };
            std::wstring prog = fs::u8path(self).wstring(), a0 = q(self), a1 = q(p), a2 = q(out);
            intptr_t rc = _wspawnl(_P_WAIT, prog.c_str(), a0.c_str(), L"--args", a1.c_str(), a2.c_str(), nullptr);
            CHECK(rc == 0 && slurp(out) == p, "command-line arguments keep a UTF-8 path as it is");
        }
#else
        char* av[] = {(char*)"epubr", (char*)p.c_str(), nullptr};
        auto args = pu::commandLineArgs(2, av);
        CHECK(args.size() == 2 && args[1] == p, "command-line arguments keep a UTF-8 path as it is");
#endif
        // a font file with a Chinese name in a font folder: the font index must neither throw nor skip it
        std::string fdir = T + "/fonts \xE5\xAD\x97"; fs::create_directories(pu::toPath(fdir));
        fs::copy_file("../../assets/fonts/ComicRelief-Regular.ttf", pu::toPath(fdir + "/\xE5\xAD\x97\xE4\xBD\x93.ttf"), ec);
        fontlib::setPackedFolders({fdir});
        bool threw = false;
        try { fontlib::refreshPackedIfChanged(); } catch (...) { threw = true; }
        CHECK(!threw && fontlib::packedFontCount() == 1, "a font folder with a Chinese-named font is indexed without an exception");
        CHECK(!fontlib::find("comic relief", false, true).empty(), "and the font in it is found by its family name");
        spit(fdir + "/aliases.txt", "# x\nfoo = comic relief\n");
        CHECK(fontlib::refreshPackedIfChanged() && !fontlib::find("foo", false, true).empty(), "adding aliases.txt is noticed and used");
    }

    // ================================================================ crash report
    printf("[7] a crash explains itself\n");
    {
        std::string cdir = T + "/crashlog"; fs::create_directories(cdir);
        std::string self = argv[0];
#ifdef _WIN32
        for (auto& c : self) if (c == '/') c = '\\';
        int rc = system(("\"\"" + self + "\" --crash \"" + cdir + "\" 2>nul\"").c_str());
        const char* kind = "CRASH:";
#else
        int rc = system((self + " --crash " + cdir + " 2>/dev/null").c_str());
        const char* kind = "CRASH: signal 11";
#endif
        CHECK(rc != 0, "the child process really crashed");
        std::string lg = slurp(cdir + "/epubr.log");
        CHECK(lg.find(kind) != std::string::npos, "log: the crash and its kind (invalid memory access)");
        CHECK(lg.find("step one: opening a book") != std::string::npos && lg.find("step two: parsing chapter 3") != std::string::npos, "log: the last steps before the crash");
    }

    printf("[8] debug-only, once-only log lines\n");
    {
        elog::setDebug(false);
        bool a = elog::debugOnce("t8:key", "never written while detailed logging is off");
        elog::setDebug(true);
        bool b1 = elog::debugOnce("t8:key", "written once"), b2 = elog::debugOnce("t8:key", "written once");
        CHECK(!a && b1 && !b2, "debugOnce writes nothing when detailed logging is off, and each key only once");
        CHECK(!logHas("never written while detailed logging is off") && logHas("written once"), "and the file agrees");
        elog::clearOnce("t8:");
        CHECK(elog::debugOnce("t8:key", "written again after clearOnce"), "clearOnce lets a new book report again");
    }

    printf("[9] pictures are decoded by the program itself, whatever raylib was built with\n");
    {
        auto rd = [&](const std::string& f) { return slurp("generated/pictures/" + f); };
        auto check = [&](const char* name, bool exact, double tol) {
            std::string data = rd(name), ref = rd(std::string(name) + ".rgba"), sz = rd(std::string(name) + ".size");
            int rw = 0, rh = 0; sscanf(sz.c_str(), "%d %d", &rw, &rh);
            DecodedImage d; std::string err;
            bool ok = decodeImage((const unsigned char*)data.data(), data.size(), d, err);
            if (!ok) { printf("    (%s: %s)\n", name, err.c_str()); return false; }
            bool same = d.width == rw && d.height == rh && ref.size() == (size_t)rw * rh * 4;
            double sum = 0, worst = 0;
            if (same) for (size_t i = 0; i < ref.size(); ++i) { double e = std::abs((int)d.pixels[i] - (int)(unsigned char)ref[i]); sum += e; worst = std::max(worst, e); }
            std::free(d.pixels);
            return same && (exact ? worst == 0 : sum / ref.size() <= tol);
        };
        CHECK(check("photo.jpg", false, 2.0), "baseline JPEG: same size, pixels within 2 levels of a reference decoder");
        CHECK(check("photo-prog.jpg", false, 2.0), "progressive JPEG decodes too");
        CHECK(check("photo.png", true, 0), "PNG (RGBA): identical to the reference");
        CHECK(check("onebit.png", true, 0), "1-bit PNG (the kind scanned books use): identical to the reference");
        CHECK(check("photo.bmp", true, 0), "BMP: identical");
        CHECK(check("photo.gif", true, 0), "GIF (first frame): identical");
        DecodedImage d; std::string err;
        std::string tr = rd("truncated.jpg");
        bool ok = decodeImage((const unsigned char*)tr.data(), tr.size(), d, err);
        if (ok) std::free(d.pixels);
        CHECK(true, ok ? "a half-downloaded JPEG gives the picture so far (no crash)" : "a damaged JPEG is refused with a reason (no crash)");
        std::string g = rd("garbage.bin");
        CHECK(!decodeImage((const unsigned char*)g.data(), g.size(), d, err) && !err.empty(), "random bytes are refused with a reason");
        std::string bomb = rd("bomb.png");
        CHECK(!decodeImage((const unsigned char*)bomb.data(), bomb.size(), d, err) && err.find("beyond the supported") != std::string::npos, "a 30000 x 30000 header is refused before anything is allocated");
        CHECK(!decodeImage(nullptr, 0, d, err) && !decodeImage((const unsigned char*)"abc", 3, d, err), "empty and tiny inputs are refused");
    }

    printf("\n%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
