#include "db.h"

#include <sqlite3.h>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <unordered_map>

#include "log.h"
#include "pathutil.h"

// ------------------------------------------------------------------ shared helpers (declared in library.h)
std::vector<std::string> seriesParts(const std::string& s) {
    std::vector<std::string> v;
    std::string cur;
    auto push = [&]() {
        size_t a = cur.find_first_not_of(" \t"), b = cur.find_last_not_of(" \t");
        if (a != std::string::npos) v.push_back(cur.substr(a, b - a + 1));
        cur.clear();
    };
    for (size_t i = 0; i < s.size(); ++i) {
        char c = s[i];
        bool sep = c == '.' && i + 1 < s.size() && s[i + 1] != ' ' && s[i + 1] != '\t' &&
                   !(i > 0 && std::isdigit((unsigned char)s[i - 1]) && std::isdigit((unsigned char)s[i + 1]));
        if (sep) push(); else cur += c;
    }
    push();
    return v;
}
std::string seriesJoin(const std::vector<std::string>& v, size_t n) {
    std::string o;
    for (size_t i = 0; i < n && i < v.size(); ++i) { if (i) o += '.'; o += v[i]; }
    return o;
}
std::string authorText(const Recent& r) {
    std::string o;
    for (auto& a : r.authors) { if (!o.empty()) o += ", "; o += a; }
    return o;
}

namespace db {
namespace {

sqlite3* g = nullptr;
std::string g_path;
std::unordered_map<std::string, sqlite3_stmt*> g_stmts;
int g_txDepth = 0;
bool g_txFailed = false;

const int SCHEMA_VERSION = 2;   // 2: books.epub_hash (+ index), books.total_chapters, book_files

// The schema: ten tables. books also keeps the reading position as chapter + fraction (pages change with the font
// size, a chapter and a fraction do not); total_pages / last_page are informational.
const char* SCHEMA_SQL = R"SQL(
CREATE TABLE IF NOT EXISTS authors (
    id              INTEGER PRIMARY KEY,
    name            TEXT NOT NULL,
    disambiguator   TEXT NOT NULL DEFAULT ''
);
CREATE INDEX IF NOT EXISTS idx_authors_name ON authors(name COLLATE NOCASE);

CREATE TABLE IF NOT EXISTS tags (
    id              INTEGER PRIMARY KEY,
    name            TEXT NOT NULL COLLATE NOCASE UNIQUE
);

CREATE TABLE IF NOT EXISTS categories (
    id              INTEGER PRIMARY KEY,
    name            TEXT NOT NULL COLLATE NOCASE UNIQUE
);

CREATE TABLE IF NOT EXISTS series (
    id                  INTEGER PRIMARY KEY,
    name                TEXT NOT NULL,
    parent_series_id    INTEGER REFERENCES series(id) ON DELETE SET NULL
);
CREATE UNIQUE INDEX IF NOT EXISTS idx_series_sibling_name ON series(COALESCE(parent_series_id, 0), name COLLATE NOCASE);

CREATE TABLE IF NOT EXISTS books (
    id              INTEGER PRIMARY KEY,
    path            TEXT NOT NULL UNIQUE,
    title           TEXT NOT NULL DEFAULT '',
    category_id     INTEGER REFERENCES categories(id) ON DELETE SET NULL,
    series_id       INTEGER REFERENCES series(id) ON DELETE SET NULL,
    series_index    REAL,
    total_pages     INTEGER NOT NULL DEFAULT 0,
    last_page       INTEGER NOT NULL DEFAULT 0,
    last_read       INTEGER,
    added_at        INTEGER NOT NULL DEFAULT (unixepoch()),
    chapter         INTEGER NOT NULL DEFAULT 0,
    chapter_frac    REAL NOT NULL DEFAULT 0,
    progress        REAL NOT NULL DEFAULT 0,
    total_chapters  INTEGER NOT NULL DEFAULT 0,
    epub_hash       BLOB
);
CREATE INDEX IF NOT EXISTS idx_books_epub_hash ON books(epub_hash);
-- size and modified time of the file when epub_hash was computed: tells a changed file from an unchanged one without reading it
CREATE TABLE IF NOT EXISTS book_files (
    book_id         INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE,
    size            INTEGER NOT NULL,
    mtime           INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS idx_books_title ON books(title);
CREATE INDEX IF NOT EXISTS idx_books_category ON books(category_id);
CREATE INDEX IF NOT EXISTS idx_books_series ON books(series_id);
CREATE INDEX IF NOT EXISTS idx_books_last_read ON books(last_read);

CREATE TABLE IF NOT EXISTS book_authors (
    book_id         INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,
    author_id       INTEGER NOT NULL REFERENCES authors(id) ON DELETE CASCADE,
    author_order    INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (book_id, author_id)
);
CREATE INDEX IF NOT EXISTS idx_book_authors_author ON book_authors(author_id);

CREATE TABLE IF NOT EXISTS book_tags (
    book_id         INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,
    tag_id          INTEGER NOT NULL REFERENCES tags(id) ON DELETE CASCADE,
    PRIMARY KEY (book_id, tag_id)
);
CREATE INDEX IF NOT EXISTS idx_book_tags_tag ON book_tags(tag_id);

CREATE TABLE IF NOT EXISTS bookmarks (
    id              INTEGER PRIMARY KEY,
    book_id         INTEGER NOT NULL REFERENCES books(id) ON DELETE CASCADE,
    page            INTEGER NOT NULL DEFAULT 0,
    label           TEXT NOT NULL DEFAULT '',
    chapter         INTEGER NOT NULL DEFAULT 0,
    frac            REAL NOT NULL DEFAULT 0
);
CREATE INDEX IF NOT EXISTS idx_bookmarks_book ON bookmarks(book_id);

CREATE TABLE IF NOT EXISTS ignored_files (
    path            TEXT PRIMARY KEY
);

CREATE TABLE IF NOT EXISTS settings (
    key             TEXT PRIMARY KEY,
    value           TEXT NOT NULL
);
)SQL";

void logErr(const std::string& what, const char* sql = nullptr) {
    elog::error("SQLite: " + what + ": " + (g ? sqlite3_errmsg(g) : "no database") + (sql ? std::string(" | ") + sql : std::string()));
}

bool exec(const char* sql) {
    char* e = nullptr;
    if (sqlite3_exec(g, sql, nullptr, nullptr, &e) != SQLITE_OK) {
        elog::error(std::string("SQLite: ") + (e ? e : "error") + " | " + sql);
        sqlite3_free(e);
        return false;
    }
    return true;
}

sqlite3_stmt* prep(const char* sql) {
    auto it = g_stmts.find(sql);
    if (it != g_stmts.end()) { sqlite3_reset(it->second); sqlite3_clear_bindings(it->second); return it->second; }
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v3(g, sql, -1, SQLITE_PREPARE_PERSISTENT, &st, nullptr) != SQLITE_OK) { logErr("prepare", sql); return nullptr; }
    g_stmts[sql] = st;
    return st;
}

void bindText(sqlite3_stmt* st, int i, const std::string& s) { sqlite3_bind_text(st, i, s.data(), (int)s.size(), SQLITE_TRANSIENT); }

// run a statement that returns no rows
bool run(sqlite3_stmt* st, const char* sql) {
    int rc = sqlite3_step(st);
    sqlite3_reset(st);
    if (rc == SQLITE_DONE || rc == SQLITE_ROW) return true;
    logErr("step", sql);
    return false;
}

// run a statement that returns one id
long long runId(sqlite3_stmt* st, const char* sql) {
    int rc = sqlite3_step(st);
    long long id = rc == SQLITE_ROW ? sqlite3_column_int64(st, 0) : 0;
    sqlite3_reset(st);
    if (rc != SQLITE_ROW && rc != SQLITE_DONE) logErr("step", sql);
    return id;
}

std::vector<std::string> splitList(const std::string& t) {
    std::vector<std::string> v;
    size_t i = 0;
    while (i <= t.size()) {
        size_t j = t.find(',', i);
        if (j == std::string::npos) j = t.size();
        std::string x = t.substr(i, j - i);
        size_t a = x.find_first_not_of(" \t"), b = x.find_last_not_of(" \t");
        if (a != std::string::npos) {
            x = x.substr(a, b - a + 1);
            bool dup = false;
            for (auto& y : v) { std::string l1 = x, l2 = y; for (auto& c : l1) c = (char)std::tolower((unsigned char)c); for (auto& c : l2) c = (char)std::tolower((unsigned char)c); if (l1 == l2) dup = true; }
            if (!dup) v.push_back(x);
        }
        i = j + 1;
    }
    return v;
}

long long nameId(const char* selectSql, const char* insertSql, const std::string& name) {
    sqlite3_stmt* st = prep(selectSql);
    if (!st) return 0;
    bindText(st, 1, name);
    long long id = runId(st, selectSql);
    if (id) return id;
    st = prep(insertSql);
    if (!st) return 0;
    bindText(st, 1, name);
    if (!run(st, insertSql)) return 0;
    return sqlite3_last_insert_rowid(g);
}

long long seriesLeaf(const std::string& path) {  // "A.B.C" -> the id of C inside B inside A
    const char* selSql = "SELECT id FROM series WHERE COALESCE(parent_series_id, 0) = ?1 AND name = ?2 COLLATE NOCASE";
    const char* insSql = "INSERT INTO series(name, parent_series_id) VALUES(?1, ?2)";
    long long parent = 0;
    for (auto& part : seriesParts(path)) {
        sqlite3_stmt* st = prep(selSql);
        if (!st) return 0;
        sqlite3_bind_int64(st, 1, parent);
        bindText(st, 2, part);
        long long id = runId(st, selSql);
        if (!id) {
            st = prep(insSql);
            if (!st) return 0;
            bindText(st, 1, part);
            if (parent) sqlite3_bind_int64(st, 2, parent); else sqlite3_bind_null(st, 2);
            if (!run(st, insSql)) return 0;
            id = sqlite3_last_insert_rowid(g);
        }
        parent = id;
    }
    return parent;
}

}  // namespace

// ------------------------------------------------------------------ open / close
// ---- schema 1 -> 2: the content hash column and index, the chapter count, the size/time cache.
// Existing rows, ids, bookmarks, reading positions and settings are untouched. epub_hash starts NULL and is filled in
// by the program in the background (only the program knows where the files are). total_pages and last_page used to
// describe the chapter being read; they now describe the whole book, so they are reset and recomputed.
static bool columnExists(const char* table, const char* column) {
    sqlite3_stmt* st = nullptr;
    bool found = false;
    std::string sql = std::string("PRAGMA table_info(") + table + ")";
    if (sqlite3_prepare_v2(g, sql.c_str(), -1, &st, nullptr) == SQLITE_OK)
        while (sqlite3_step(st) == SQLITE_ROW) { const unsigned char* n = sqlite3_column_text(st, 1); if (n && std::string((const char*)n) == column) found = true; }
    if (st) sqlite3_finalize(st);
    return found;
}

static bool migrateTo2(std::string& err) {
    elog::Op op("migrate library database", "schema 1 -> 2: " + g_path);
    long long books = 0;
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(g, "SELECT COUNT(*) FROM books", -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) books = sqlite3_column_int64(st, 0);
        if (st) sqlite3_finalize(st);
    }
    // a safety copy first: a schema change is the one thing here that cannot simply be undone
    std::string bak = g_path + ".schema1.bak", why;
    if (books > 0) {
        if (exportTo(bak, why)) op.info("kept a copy of the old library at " + bak);
        else op.warn("could not keep a copy of the old library (" + why + "): migrating anyway");
    }
    Tx tx;
    bool ok = true;
    if (!columnExists("books", "epub_hash")) ok = ok && exec("ALTER TABLE books ADD COLUMN epub_hash BLOB");
    else op.warn("books.epub_hash already exists (partly migrated library?): keeping it");
    if (!columnExists("books", "total_chapters")) ok = ok && exec("ALTER TABLE books ADD COLUMN total_chapters INTEGER NOT NULL DEFAULT 0");
    ok = ok && exec("CREATE INDEX IF NOT EXISTS idx_books_epub_hash ON books(epub_hash)");
    ok = ok && exec("CREATE TABLE IF NOT EXISTS book_files (book_id INTEGER PRIMARY KEY REFERENCES books(id) ON DELETE CASCADE, size INTEGER NOT NULL, mtime INTEGER NOT NULL)");
    ok = ok && exec("UPDATE books SET total_pages = 0, last_page = 0");
    ok = ok && exec("PRAGMA user_version = 2");
    if (!ok) {
        tx.fail();
        err = std::string("could not upgrade the library database: ") + sqlite3_errmsg(g);
        op.fail(err, "library not opened; the old file is unchanged");
        return false;
    }
    op.done(std::to_string(books) + " book(s) kept; their hashes are computed in the background");
    return true;
}

bool open(const std::string& pathUtf8, std::string& err) {
    close();
    g_path = pathUtf8;
    if (sqlite3_open_v2(pathUtf8.c_str(), &g, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) != SQLITE_OK) {
        err = g ? sqlite3_errmsg(g) : "cannot open the database file";
        if (g) { sqlite3_close(g); g = nullptr; }
        return false;
    }
    sqlite3_busy_timeout(g, 3000);
    exec("PRAGMA foreign_keys = ON");
    {  // is the file really a healthy database?
        sqlite3_stmt* st = nullptr;
        std::string res = "?";
        if (sqlite3_prepare_v2(g, "PRAGMA quick_check(1)", -1, &st, nullptr) == SQLITE_OK) {
            if (sqlite3_step(st) == SQLITE_ROW) { const unsigned char* t = sqlite3_column_text(st, 0); res = t ? (const char*)t : "?"; }
        } else res = sqlite3_errmsg(g);
        if (st) sqlite3_finalize(st);
        if (res != "ok") { err = "the database is damaged (" + res + ")"; sqlite3_close(g); g = nullptr; return false; }
    }
    int ver = 0;
    {
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(g, "PRAGMA user_version", -1, &st, nullptr) == SQLITE_OK && sqlite3_step(st) == SQLITE_ROW) ver = sqlite3_column_int(st, 0);
        if (st) sqlite3_finalize(st);
    }
    if (ver > SCHEMA_VERSION) elog::warn("The library database was made by a newer epubr (schema " + std::to_string(ver) + "); opening it anyway");
    if (ver < 1) {
        Tx tx;
        if (!exec(SCHEMA_SQL) || !exec(("PRAGMA user_version = " + std::to_string(SCHEMA_VERSION)).c_str())) { tx.fail(); err = "could not create the library tables"; elog::error("Creating the library tables failed: " + std::string(sqlite3_errmsg(g))); return false; }
        elog::info("Created a new library database (schema " + std::to_string(SCHEMA_VERSION) + "): " + pathUtf8);
    } else if (ver < 2) {
        if (!migrateTo2(err)) return false;
    }
    return true;
}

void close() {
    for (auto& kv : g_stmts) sqlite3_finalize(kv.second);
    g_stmts.clear();
    if (g) { sqlite3_close(g); g = nullptr; }
    g_txDepth = 0;
    g_txFailed = false;
}
bool isOpen() { return g != nullptr; }
const std::string& path() { return g_path; }

Tx::Tx() : owner(g && g_txDepth == 0) {
    if (!g) return;
    if (g_txDepth == 0) { g_txFailed = false; exec("BEGIN IMMEDIATE"); }
    ++g_txDepth;
}
Tx::~Tx() {
    if (!g) return;
    if (failed) g_txFailed = true;
    if (--g_txDepth == 0) exec(g_txFailed ? "ROLLBACK" : "COMMIT");
}
void Tx::fail() { failed = true; g_txFailed = true; }

// ------------------------------------------------------------------ writing
bool saveBook(Recent& b, std::string& err) {
    if (!g) { err = "no database"; return false; }
    Tx tx;
    long long catId = b.cat.empty() ? 0 : nameId("SELECT id FROM categories WHERE name = ?1", "INSERT INTO categories(name) VALUES(?1)", b.cat);
    long long serId = b.series.empty() ? 0 : seriesLeaf(b.series);
    long long now = (long long)time(nullptr);
    long long added = b.added ? b.added : now;

    static const char* INS =
        "INSERT INTO books(path, title, category_id, series_id, series_index, total_pages, last_page, last_read, added_at, chapter, chapter_frac, progress, total_chapters, epub_hash) "
        "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14) "
        "ON CONFLICT(path) DO UPDATE SET title = excluded.title, category_id = excluded.category_id, series_id = excluded.series_id, "
        "series_index = excluded.series_index, total_pages = excluded.total_pages, last_page = excluded.last_page, last_read = excluded.last_read, "
        "chapter = excluded.chapter, chapter_frac = excluded.chapter_frac, progress = excluded.progress, total_chapters = excluded.total_chapters, "
        "epub_hash = excluded.epub_hash RETURNING id";
    static const char* UPD =
        "UPDATE books SET path = ?1, title = ?2, category_id = ?3, series_id = ?4, series_index = ?5, total_pages = ?6, last_page = ?7, "
        "last_read = ?8, added_at = ?9, chapter = ?10, chapter_frac = ?11, progress = ?12, total_chapters = ?13, epub_hash = ?14 WHERE id = ?15";
    const char* sql = b.dbId ? UPD : INS;
    sqlite3_stmt* st = prep(sql);
    if (!st) { tx.fail(); err = "prepare failed"; return false; }
    bindText(st, 1, b.path);
    bindText(st, 2, b.title);
    if (catId) sqlite3_bind_int64(st, 3, catId); else sqlite3_bind_null(st, 3);
    if (serId) sqlite3_bind_int64(st, 4, serId); else sqlite3_bind_null(st, 4);
    if (b.seriesNo > 0) sqlite3_bind_double(st, 5, b.seriesNo); else sqlite3_bind_null(st, 5);
    sqlite3_bind_int(st, 6, b.totalPages);
    sqlite3_bind_int(st, 7, b.lastPage);
    if (b.last) sqlite3_bind_int64(st, 8, b.last); else sqlite3_bind_null(st, 8);
    sqlite3_bind_int64(st, 9, added);
    sqlite3_bind_int(st, 10, b.chap);
    sqlite3_bind_double(st, 11, b.frac);
    sqlite3_bind_double(st, 12, b.prog);
    sqlite3_bind_int(st, 13, b.totalChapters);
    if (b.hash.size() == 32) sqlite3_bind_blob(st, 14, b.hash.data(), 32, SQLITE_TRANSIENT); else sqlite3_bind_null(st, 14);   // the raw digest, never hex
    if (b.dbId) sqlite3_bind_int64(st, 15, b.dbId);
    long long id = b.dbId;
    int rc = sqlite3_step(st);
    if (rc == SQLITE_ROW) id = sqlite3_column_int64(st, 0);
    else if (rc != SQLITE_DONE) { err = sqlite3_errmsg(g); logErr("saving \"" + b.title + "\"", sql); sqlite3_reset(st); tx.fail(); return false; }
    sqlite3_reset(st);
    if (!id) { tx.fail(); err = "no row id"; return false; }
    b.dbId = id;

    if (b.fsize > 0) {   // when the hash was made: lets a later scan tell an unchanged file from an edited one without reading it
        const char* fsql = "INSERT INTO book_files(book_id, size, mtime) VALUES(?1, ?2, ?3) ON CONFLICT(book_id) DO UPDATE SET size = excluded.size, mtime = excluded.mtime";
        sqlite3_stmt* fs2 = prep(fsql);
        if (fs2) { sqlite3_bind_int64(fs2, 1, id); sqlite3_bind_int64(fs2, 2, b.fsize); sqlite3_bind_int64(fs2, 3, b.fmtime); run(fs2, fsql); }
    }

    // authors (ordered) and tags
    {
        const char* del = "DELETE FROM book_authors WHERE book_id = ?1";
        sqlite3_stmt* d = prep(del);
        if (d) { sqlite3_bind_int64(d, 1, id); run(d, del); }
        int order = 0;
        for (auto& a : b.authors) {
            long long aid = nameId("SELECT id FROM authors WHERE name = ?1 COLLATE NOCASE AND disambiguator = ''", "INSERT INTO authors(name) VALUES(?1)", a);
            if (!aid) continue;
            const char* ins = "INSERT OR IGNORE INTO book_authors(book_id, author_id, author_order) VALUES(?1, ?2, ?3)";
            sqlite3_stmt* s2 = prep(ins);
            if (!s2) continue;
            sqlite3_bind_int64(s2, 1, id); sqlite3_bind_int64(s2, 2, aid); sqlite3_bind_int(s2, 3, order++);
            run(s2, ins);
        }
        const char* del2 = "DELETE FROM book_tags WHERE book_id = ?1";
        d = prep(del2);
        if (d) { sqlite3_bind_int64(d, 1, id); run(d, del2); }
        for (auto& t : splitList(b.tags)) {
            long long tid = nameId("SELECT id FROM tags WHERE name = ?1", "INSERT INTO tags(name) VALUES(?1)", t);
            if (!tid) continue;
            const char* ins = "INSERT OR IGNORE INTO book_tags(book_id, tag_id) VALUES(?1, ?2)";
            sqlite3_stmt* s2 = prep(ins);
            if (!s2) continue;
            sqlite3_bind_int64(s2, 1, id); sqlite3_bind_int64(s2, 2, tid);
            run(s2, ins);
        }
    }
    return true;
}

bool removeBook(Recent& b) {
    if (!g || !b.dbId) return true;
    const char* sql = "DELETE FROM books WHERE id = ?1";
    sqlite3_stmt* st = prep(sql);
    if (!st) return false;
    sqlite3_bind_int64(st, 1, b.dbId);
    bool ok = run(st, sql);
    if (ok) b.dbId = 0;
    return ok;
}

bool saveMarks(const std::vector<Mark>& marks) {
    if (!g) return false;
    Tx tx;
    if (!exec("DELETE FROM bookmarks")) { tx.fail(); return false; }
    const char* sql = "INSERT INTO bookmarks(book_id, page, label, chapter, frac) VALUES(?1, ?2, ?3, ?4, ?5)";
    for (size_t i = marks.size(); i-- > 0;) {  // oldest first, so ids grow with age and "newest first" is id DESC
        const Mark& m = marks[i];
        if (!m.bookId) continue;
        sqlite3_stmt* st = prep(sql);
        if (!st) { tx.fail(); return false; }
        sqlite3_bind_int64(st, 1, m.bookId);
        sqlite3_bind_int(st, 2, m.page);
        bindText(st, 3, m.label);
        sqlite3_bind_int(st, 4, m.chap);
        sqlite3_bind_double(st, 5, m.frac);
        if (!run(st, sql)) { tx.fail(); return false; }
    }
    return true;
}

bool saveIgnored(const std::vector<std::string>& paths) {
    if (!g) return false;
    Tx tx;
    if (!exec("DELETE FROM ignored_files")) { tx.fail(); return false; }
    const char* sql = "INSERT OR IGNORE INTO ignored_files(path) VALUES(?1)";
    for (auto& p : paths) {
        sqlite3_stmt* st = prep(sql);
        if (!st) { tx.fail(); return false; }
        bindText(st, 1, p);
        if (!run(st, sql)) { tx.fail(); return false; }
    }
    return true;
}

bool saveSettings(const std::map<std::string, std::string>& kv) {
    if (!g) return false;
    Tx tx;
    const char* sql = "INSERT INTO settings(key, value) VALUES(?1, ?2) ON CONFLICT(key) DO UPDATE SET value = excluded.value";
    for (auto& e : kv) {
        sqlite3_stmt* st = prep(sql);
        if (!st) { tx.fail(); return false; }
        bindText(st, 1, e.first);
        bindText(st, 2, e.second);
        if (!run(st, sql)) { tx.fail(); return false; }
    }
    return true;
}

void pruneOrphans() {
    if (!g) return;
    Tx tx;
    exec("DELETE FROM authors WHERE id NOT IN (SELECT author_id FROM book_authors)");
    exec("DELETE FROM tags WHERE id NOT IN (SELECT tag_id FROM book_tags)");
    exec("DELETE FROM categories WHERE id NOT IN (SELECT category_id FROM books WHERE category_id IS NOT NULL)");
    for (int i = 0; i < 12; ++i) {  // sub-series first, then the parents they leave childless
        exec("DELETE FROM series WHERE id NOT IN (SELECT series_id FROM books WHERE series_id IS NOT NULL) "
             "AND id NOT IN (SELECT parent_series_id FROM series WHERE parent_series_id IS NOT NULL)");
        if (sqlite3_changes(g) == 0) break;
    }
}

bool clearLibrary() {
    if (!g) return false;
    Tx tx;
    bool ok = exec("DELETE FROM bookmarks") && exec("DELETE FROM books") && exec("DELETE FROM ignored_files");
    if (!ok) { tx.fail(); return false; }
    pruneOrphans();
    return true;
}

// ------------------------------------------------------------------ reading
bool loadAll(Loaded& out, std::string& err) {
    if (!g) { err = "no database"; return false; }
    out = Loaded();

    struct SRow { std::string name; long long parent; };
    std::unordered_map<long long, SRow> ser;
    std::unordered_map<long long, std::vector<std::string>> authors, tags;
    {
        sqlite3_stmt* st = prep("SELECT id, name, COALESCE(parent_series_id, 0) FROM series");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) ser[sqlite3_column_int64(st, 0)] = {(const char*)sqlite3_column_text(st, 1), sqlite3_column_int64(st, 2)};
        sqlite3_reset(st);
        st = prep("SELECT ba.book_id, a.name FROM book_authors ba JOIN authors a ON a.id = ba.author_id ORDER BY ba.book_id, ba.author_order");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) authors[sqlite3_column_int64(st, 0)].push_back((const char*)sqlite3_column_text(st, 1));
        sqlite3_reset(st);
        st = prep("SELECT bt.book_id, t.name FROM book_tags bt JOIN tags t ON t.id = bt.tag_id ORDER BY bt.book_id, t.name COLLATE NOCASE");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) tags[sqlite3_column_int64(st, 0)].push_back((const char*)sqlite3_column_text(st, 1));
        sqlite3_reset(st);
    }
    auto seriesPath = [&](long long id) {
        std::vector<std::string> parts;
        for (int depth = 0; id && depth < 24; ++depth) {
            auto it = ser.find(id);
            if (it == ser.end()) break;
            parts.insert(parts.begin(), it->second.name);
            id = it->second.parent;
        }
        return seriesJoin(parts, parts.size());
    };
    {
        sqlite3_stmt* st = prep(
            "SELECT b.id, b.path, b.title, b.chapter, b.chapter_frac, b.progress, COALESCE(b.series_index, 0), b.total_pages, b.last_page, "
            "COALESCE(b.last_read, 0), b.added_at, COALESCE(c.name, ''), COALESCE(b.series_id, 0), b.total_chapters, b.epub_hash, "
            "COALESCE(f.size, 0), COALESCE(f.mtime, 0) "
            "FROM books b LEFT JOIN categories c ON c.id = b.category_id LEFT JOIN book_files f ON f.book_id = b.id ORDER BY b.id");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) {
            Recent r;
            r.dbId = sqlite3_column_int64(st, 0);
            r.path = (const char*)sqlite3_column_text(st, 1);
            r.title = (const char*)sqlite3_column_text(st, 2);
            r.chap = sqlite3_column_int(st, 3);
            r.frac = (float)sqlite3_column_double(st, 4);
            r.prog = (float)sqlite3_column_double(st, 5);
            r.seriesNo = (float)sqlite3_column_double(st, 6);
            r.totalPages = sqlite3_column_int(st, 7);
            r.lastPage = sqlite3_column_int(st, 8);
            r.last = sqlite3_column_int64(st, 9);
            r.added = sqlite3_column_int64(st, 10);
            r.cat = (const char*)sqlite3_column_text(st, 11);
            r.series = seriesPath(sqlite3_column_int64(st, 12));
            r.totalChapters = sqlite3_column_int(st, 13);
            int hb = sqlite3_column_bytes(st, 14);
            if (hb == 32) r.hash.assign((const char*)sqlite3_column_blob(st, 14), 32);
            else if (hb != 0) elog::warn("Library book \"" + r.title + "\" has a stored hash of " + std::to_string(hb) + " bytes instead of 32: ignored, it will be recomputed");
            r.fsize = sqlite3_column_int64(st, 15);
            r.fmtime = sqlite3_column_int64(st, 16);
            auto a = authors.find(r.dbId);
            if (a != authors.end()) r.authors = a->second;
            auto t = tags.find(r.dbId);
            if (t != tags.end()) for (auto& x : t->second) { if (!r.tags.empty()) r.tags += ", "; r.tags += x; }
            out.books.push_back(std::move(r));
        }
        sqlite3_reset(st);
    }
    {
        sqlite3_stmt* st = prep("SELECT bm.book_id, b.path, bm.page, bm.label, bm.chapter, bm.frac FROM bookmarks bm JOIN books b ON b.id = bm.book_id ORDER BY bm.id DESC");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) {
            Mark m;
            m.bookId = sqlite3_column_int64(st, 0);
            m.path = (const char*)sqlite3_column_text(st, 1);
            m.page = sqlite3_column_int(st, 2);
            m.label = (const char*)sqlite3_column_text(st, 3);
            m.chap = sqlite3_column_int(st, 4);
            m.frac = (float)sqlite3_column_double(st, 5);
            out.marks.push_back(std::move(m));
        }
        sqlite3_reset(st);
        st = prep("SELECT path FROM ignored_files ORDER BY path");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) out.ignored.push_back((const char*)sqlite3_column_text(st, 0));
        sqlite3_reset(st);
        st = prep("SELECT key, value FROM settings");
        if (!st) { err = sqlite3_errmsg(g); return false; }
        while (sqlite3_step(st) == SQLITE_ROW) out.settings[(const char*)sqlite3_column_text(st, 0)] = (const char*)sqlite3_column_text(st, 1);
        sqlite3_reset(st);
    }
    return true;
}

long long countBooks() {
    if (!g) return 0;
    sqlite3_stmt* st = prep("SELECT COUNT(*) FROM books");
    return st ? runId(st, "count") : 0;
}

// ------------------------------------------------------------------ backups
std::vector<long long> findIdsByHash(const std::string& digest) {
    std::vector<long long> ids;
    if (!g || digest.size() != 32) return ids;
    const char* sql = "SELECT id FROM books WHERE epub_hash = ?1 ORDER BY id";
    sqlite3_stmt* st = prep(sql);
    if (!st) return ids;
    sqlite3_bind_blob(st, 1, digest.data(), 32, SQLITE_TRANSIENT);
    while (sqlite3_step(st) == SQLITE_ROW) ids.push_back(sqlite3_column_int64(st, 0));
    sqlite3_reset(st);
    return ids;
}

std::string explainHashLookup() {
    std::string out;
    if (!g) return out;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(g, "EXPLAIN QUERY PLAN SELECT id FROM books WHERE epub_hash = ?1", -1, &st, nullptr) == SQLITE_OK) {
        std::string z(32, 'x');
        sqlite3_bind_blob(st, 1, z.data(), 32, SQLITE_TRANSIENT);
        while (sqlite3_step(st) == SQLITE_ROW) { const unsigned char* d = sqlite3_column_text(st, 3); if (d) out += std::string((const char*)d) + "\n"; }
    }
    if (st) sqlite3_finalize(st);
    return out;
}

bool exportTo(const std::string& pathUtf8, std::string& err) {
    if (!g) { err = "no database"; return false; }
    std::error_code ec;
    std::filesystem::remove(pu::toPath(pathUtf8), ec);  // VACUUM INTO needs a file that does not exist
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(g, "VACUUM INTO ?1", -1, &st, nullptr) != SQLITE_OK) { err = sqlite3_errmsg(g); return false; }
    sqlite3_bind_text(st, 1, pathUtf8.data(), (int)pathUtf8.size(), SQLITE_TRANSIENT);
    int rc = sqlite3_step(st);
    sqlite3_finalize(st);
    if (rc != SQLITE_DONE) { err = sqlite3_errmsg(g); return false; }
    return true;
}

bool isLibraryFile(const std::string& pathUtf8) {
    sqlite3* h = nullptr;
    if (sqlite3_open_v2(pathUtf8.c_str(), &h, SQLITE_OPEN_READONLY, nullptr) != SQLITE_OK) { if (h) sqlite3_close(h); return false; }
    bool ok = false;
    sqlite3_stmt* st = nullptr;
    if (sqlite3_prepare_v2(h, "SELECT COUNT(*) FROM sqlite_master WHERE name IN ('books', 'bookmarks', 'settings', 'series')", -1, &st, nullptr) == SQLITE_OK &&
        sqlite3_step(st) == SQLITE_ROW)
        ok = sqlite3_column_int(st, 0) == 4;
    if (st) sqlite3_finalize(st);
    sqlite3_close(h);
    return ok;
}

}  // namespace db
