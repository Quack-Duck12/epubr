#include "app.h"

namespace app {


// ---------------------------------------------------------------- library logic
std::string lc(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
void utf8Pop(std::string& s) {
    if (s.empty()) return;
    size_t n = s.size() - 1;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
    s.erase(n);
}
Recent* findRec(const std::string& p) { return findRecKey(p); }
int statusOf(const Recent& e) { return e.prog >= 0.97f ? 2 : (e.prog > 0.004f || e.chap > 0 || e.frac > 0.01f) ? 1 : 0; }
std::vector<std::string> splitTags(const std::string& t) {
    std::vector<std::string> v;
    std::stringstream ss(t);
    std::string x;
    while (std::getline(ss, x, ',')) { x = trim(x); if (!x.empty() && std::find(v.begin(), v.end(), x) == v.end()) v.push_back(x); }
    return v;
}
std::string joinTags(const std::vector<std::string>& v) {
    std::string o;
    for (auto& x : v) { if (!o.empty()) o += ", "; o += x; }
    return o;
}
bool hasTag(const Recent& e, const std::string& tag) {
    for (auto& x : splitTags(e.tags)) if (lc(x) == lc(tag)) return true;
    return false;
}
// distinct values for a browse dimension (1 category, 2 tag, 3 series), sorted
std::vector<std::string> valuesOf(int dim) {
    std::vector<std::string> v;
    auto add = [&](const std::string& x) {
        if (x.empty()) return;
        for (auto& y : v) if (lc(y) == lc(x)) return;
        v.push_back(x);
    };
    for (auto& e : A.saved) {
        if (dim == 1) add(e.cat);
        else if (dim == 2) for (auto& t : splitTags(e.tags)) add(t);
        else if (dim == 3) add(e.series);
    }
    std::sort(v.begin(), v.end(), [](const std::string& a, const std::string& b) { return lc(a) < lc(b); });
    return v;
}
// ---- series hierarchy: "Warhammer.Warhammer 40,000.Horus Heresy" is a series, inside a series, inside a series.
// A dot separates levels unless it is followed by a space ("Dr. Who") or sits between digits ("Vol 1.5").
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
bool seriesUnder(const std::string& series, const std::string& prefix) {  // is `series` the prefix series or inside it?
    auto a = seriesParts(series), p = seriesParts(prefix);
    if (p.empty() || a.size() < p.size()) return false;
    for (size_t i = 0; i < p.size(); ++i) if (lc(a[i]) != lc(p[i])) return false;
    return true;
}
// natural order: "Book 2" before "Book 10"
int natCmp(const std::string& x, const std::string& y) {
    size_t i = 0, j = 0;
    while (i < x.size() && j < y.size()) {
        if (std::isdigit((unsigned char)x[i]) && std::isdigit((unsigned char)y[j])) {
            size_t a = i, b = j;
            while (a < x.size() && x[a] == '0') ++a;
            while (b < y.size() && y[b] == '0') ++b;
            size_t ea = a, eb = b;
            while (ea < x.size() && std::isdigit((unsigned char)x[ea])) ++ea;
            while (eb < y.size() && std::isdigit((unsigned char)y[eb])) ++eb;
            if (ea - a != eb - b) return ea - a < eb - b ? -1 : 1;
            int c = x.compare(a, ea - a, y, b, eb - b);
            if (c) return c < 0 ? -1 : 1;
            i = ea; j = eb;
        } else {
            char cx = (char)std::tolower((unsigned char)x[i]), cy = (char)std::tolower((unsigned char)y[j]);
            if (cx != cy) return cx < cy ? -1 : 1;
            ++i; ++j;
        }
    }
    return (x.size() - i) == (y.size() - j) ? 0 : (x.size() - i) < (y.size() - j) ? -1 : 1;
}
int cmpSeries(const std::string& a, const std::string& b) {  // level by level
    auto pa = seriesParts(a), pb = seriesParts(b);
    for (size_t i = 0; i < pa.size() && i < pb.size(); ++i) { int c = natCmp(pa[i], pb[i]); if (c) return c; }
    return pa.size() == pb.size() ? 0 : pa.size() < pb.size() ? -1 : 1;
}

bool matchesFilter(const Recent& e, const std::string& q) {
    const std::string& f = A.hVal;
    if (!f.empty()) {
        if (A.hDim == 0) { int st = statusOf(e); if ((f == "#reading" && st != 1) || (f == "#unread" && st != 0) || (f == "#finished" && st != 2)) return false; }
        else if (A.hDim == 1) { if (f == "#none" ? !e.cat.empty() : lc(e.cat) != lc(f)) return false; }
        else if (A.hDim == 2) { if (f == "#missing") { if (e.miss != 1) return false; } else if (f == "#none" ? !e.tags.empty() : !hasTag(e, f)) return false; }
        else if (A.hDim == 3) { if (f == "#none" ? !e.series.empty() : !seriesUnder(e.series, f)) return false; }
    }
    return q.empty() || lc(e.title + "\n" + authorText(e) + "\n" + e.cat + "\n" + e.tags + "\n" + e.series).find(q) != std::string::npos;
}
void fixFilter() {  // a chip whose books are gone falls back to All
    if (A.hVal == "#missing") { for (auto& e : A.saved) if (e.miss == 1) return; A.hVal.clear(); return; }
    if (A.hVal.empty() || A.hVal[0] == '#') return;
    if (A.hDim == 3) {  // a series path stays while any book is inside it
        for (auto& e : A.saved) if (seriesUnder(e.series, A.hVal)) return;
        A.hVal.clear();
        return;
    }
    auto v = valuesOf(A.hDim);
    for (auto& x : v) if (lc(x) == lc(A.hVal)) return;
    A.hVal.clear();
}
std::string absPath(const std::string& p) { return pu::absolute(p); }

// Does a library entry's file exist? Also heals entries stored in the wrong encoding, and logs why a file is missing (once).
bool libFileExists(Recent& e) {
    if (!pu::validUtf8(e.path)) {
        std::string f = pu::repair(e.path);
        if (f != e.path) { elog::info("Converted a library path from the ANSI code page to UTF-8: " + pu::escapeBytes(e.path) + " -> " + f); e.path = f; e.pkey.clear(); markSave(); }
    }
    std::string why;
    if (pu::exists(e.path, &why)) { e.miss = 0; return true; }
    e.miss = 1;
    if (A.missLogged < 10 && elog::warnOnce("missing:" + pu::key(e.path), "Library file not found: " + e.path + " | bytes=" + pu::escapeBytes(e.path) +
                   " | utf8=" + (pu::validUtf8(e.path) ? "valid" : "INVALID") + " | " + why)) ++A.missLogged;
    return false;
}

// The library is checked for missing files a few books per frame (start, window focus, restore), not on every redraw.
void startHashScan() { A.hashScan = true; A.hashCursor = 0; A.hashedFirst = A.hashedChanged = A.hashFailed = 0; A.hasher.reset(); A.pagesScan = true; A.pagesCursor = 0; }
void startMissScan() { A.missScan = true; A.missCursor = 0; startHashScan(); }

// Books that were never opened since the page model changed have no page or chapter total yet: read just the archive's
// chapter list (no text) to fill them in, so the library can show \"245 / 800\" for every book.
void pumpPagesScan() {
    if (!A.pagesScan) return;
    double t0 = GetTime();
    int filled = 0;
    while (A.pagesCursor < A.saved.size() && GetTime() - t0 < 0.004) {
        Recent& e = A.saved[A.pagesCursor++];
        if (e.totalPages > 0 && e.totalChapters > 0) continue;
        if (e.miss == 1 || !pu::exists(e.path)) continue;
        Epub ep;
        std::string err;
        bool ok = false;
        try { ok = ep.load(e.path.c_str(), err, true); } catch (...) { err = "exception while reading the chapter list"; }
        if (!ok) { elog::warnOnce("pages:" + pu::key(e.path), "Cannot read the chapter list of \"" + e.title + "\" (" + e.path + ") to count its pages: " + err); continue; }
        pages::Model m = pages::build(ep.csizes);
        e.totalPages = (int)m.total;
        e.totalChapters = (int)m.per.size();
        pages::Where w = pages::at(m, e.chap, std::clamp(e.frac, 0.0f, 1.0f));
        e.lastPage = e.prog > 0 ? w.page : 0;
        markSave();
        ++filled;
    }
    if (filled) A.dirty = true;
    if (A.pagesCursor >= A.saved.size()) A.pagesScan = false;
}

// Background pass: every library book gets its SHA-256 (new ones, and ones whose file changed since it was computed),
// a slice of a file per frame so the window never stalls. Missing and unreadable files are reported once and skipped.
void pumpHashScan() {
    if (!A.hashScan) return;
    double t0 = GetTime();
    while (GetTime() - t0 < 0.005) {
        if (!A.hasher) {
            while (A.hashCursor < A.saved.size() && GetTime() - t0 < 0.005) {
                Recent& e = A.saved[A.hashCursor];
                long long sz = 0, mt = 0;
                if (e.miss != 1 && pu::fileStat(e.path, sz, mt) && libhash::needsHash(e, sz, mt)) {
                    auto h = std::make_unique<hashing::FileHasher>();
                    std::string err;
                    if (h->begin(e.path, err)) { A.hasher = std::move(h); A.hasherPath = e.path; A.hasherSize = sz; A.hasherMtime = mt; break; }
                    ++A.hashFailed;
                    elog::warnOnce("hashfail:" + pu::key(e.path), "Cannot compute the SHA-256 of \"" + e.title + "\" (" + e.path + "): " + err + " [skipped: the book still opens, but it cannot be recognised if it is moved]");
                } else if (e.miss != 1 && sz == 0 && mt == 0 && !pu::exists(e.path)) {
                    elog::debug("Hash scan: \"" + e.title + "\" is not at " + e.path + ": nothing to hash");
                }
                ++A.hashCursor;
            }
            if (!A.hasher) {
                if (A.hashCursor >= A.saved.size()) {
                    A.hashScan = false;
                    if (A.hashedFirst || A.hashedChanged || A.hashFailed)
                        elog::info("Hash scan finished: " + std::to_string(A.hashedFirst) + " new hash(es), " + std::to_string(A.hashedChanged) + " changed file(s), " + std::to_string(A.hashFailed) + " failed");
                    else elog::debug("Hash scan finished: every library book already has an up-to-date hash");
                }
                return;
            }
        }
        if (A.hasher->step(512 * 1024)) continue;
        // this file is finished (or failed)
        std::unique_ptr<hashing::FileHasher> h = std::move(A.hasher);
        Recent* e = findRecKey(A.hasherPath);
        if (!e) { elog::debug("Hash scan: " + A.hasherPath + " left the library while it was being hashed"); continue; }
        if (h->failed()) {
            ++A.hashFailed;
            elog::warnOnce("hashfail:" + pu::key(e->path), "Cannot compute the SHA-256 of \"" + e->title + "\" (" + e->path + "): " + h->error() + " [skipped]");
            ++A.hashCursor;
            continue;
        }
        long long sz = 0, mt = 0;
        if (!pu::fileStat(e->path, sz, mt) || sz != A.hasherSize || mt != A.hasherMtime) {
            elog::debug("Hash scan: " + e->path + " changed while it was being hashed; it will be hashed again next time");
            ++A.hashCursor;
            continue;
        }
        std::string old = e->hash;
        libhash::HashChange c = libhash::applyHash(*e, h->digest(), sz, mt);
        e->miss = 0;
        markSave();
        if (c == libhash::HashChange::First) { ++A.hashedFirst; elog::debug("SHA-256 of \"" + e->title + "\": " + hashing::shortId(e->hash) + " (" + std::to_string(sz) + " bytes)"); }
        else if (c == libhash::HashChange::Changed) {
            ++A.hashedChanged;
            elog::info("The file of \"" + e->title + "\" changed since it was last hashed (" + e->path + "): SHA-256 " + hashing::shortId(old) + " -> " + hashing::shortId(e->hash) +
                       ". Its reading position and bookmarks were kept");
        } else elog::debug("\"" + e->title + "\": file was touched but its content is unchanged (SHA-256 " + hashing::shortId(e->hash) + ")");
        ++A.hashCursor;
    }
}
void pumpMissScan() {
    if (!A.missScan) return;
    bool changed = false;
    for (int n = 0; n < 60 && A.missCursor < A.saved.size(); ++n, ++A.missCursor) {
        Recent& e = A.saved[A.missCursor];
        int8_t before = e.miss;
        libFileExists(e);
        if (e.miss != before) changed = true;
    }
    if (A.missCursor >= A.saved.size() && A.missScan) {
        A.missScan = false;
        int n = 0;
        for (auto& e : A.saved) if (e.miss == 1) ++n;
        if (n > 10) elog::warnOnce("missing-total:" + std::to_string(n), std::to_string(n) + " library files were not found (only the first 10 are listed above): moved, renamed, or on a drive that is not connected");
    }
    if (changed) A.dirty = true;
}
int countMissing() { int n = 0; for (auto& e : A.saved) if (e.miss == 1) ++n; return n; }

// point a missing book at the file's new place
void locateFile(const std::string& p) {
    Recent* e = findRec(p);
    if (!e) return;
    std::string err, np = pickEpub(err);
    if (np.empty()) { if (!err.empty()) toast(err); return; }
    np = absPath(np);
    Recent* other = findRec(np);
    if (other && other != e) { toast("That file is already in your library"); return; }
    elog::info("Located a missing book: " + e->path + " -> " + np);
    for (auto& m : A.marks) if (samePath(m.path, p)) m.path = np;
    e->path = np; e->pkey.clear(); e->miss = -1;
    saveState();
    toast("File located");
    A.dirty = true;
}
void goHome() {
    if (!A.book) return;
    saveState();
    closePanel();
    clearSel();
    clearImages();
    A.matches.clear(); A.findQ.clear(); A.curMatch = -1;
    A.book.reset();
    A.bookPath.clear();
    A.cum.clear();
    A.doc = Chapter();
    A.lay = Layout();
    A.pageTops.clear();
    A.maxScroll = A.scroll = A.target = 0;
    A.back.clear();
    bookfonts::summarize(A.fonts);
    A.fonts.clearBookFonts();
    elog::info("Book closed" + (A.book ? " \"" + A.book->title + "\"" : std::string()));
    elog::setContext("");
    SetWindowTitle("epubr");
    A.dirty = true;
}
void addFolder(const std::string& dir, bool quiet, bool recursive) {
    if (!quiet) A.importQuiet = false;                       // a manual import always reports
    else if (A.importQ.empty()) A.importQuiet = true;
    std::string err;
    int skipped = 0;
    std::vector<std::string> found = pu::scanEpubs(dir, recursive, &err, &skipped);   // wide-character safe, UTF-8 results
    if (!err.empty()) elog::warnOnce("scan:" + dir, "Could not scan " + dir + ": " + err);
    if (skipped) elog::warnOnce("scanskip:" + dir, "Scan of " + dir + " skipped " + std::to_string(skipped) + " entr" + (skipped == 1 ? "y" : "ies") + " it could not read");
    if (!quiet) elog::info("Scanned " + dir + (recursive ? " (with subfolders)" : "") + ": " + std::to_string(found.size()) + " .epub file(s)");
    for (auto& f : found) A.importQ.push_back(f);
    if (found.empty() && !quiet) toast(err.empty() ? "No .epub files found" : "Could not read that folder");
    A.dirty = true;
}
void folderDialog() {
    std::string err, p = pickFolder(err);
    if (!p.empty()) addFolder(p);
    else if (!err.empty()) toast(err);
    A.dirty = true;
}
void pumpImport() {  // a few ms per frame so a big folder never freezes the window
    if (A.importQ.empty()) return;
    double t0 = GetTime();
    long long now = (long long)time(nullptr);
    while (!A.importQ.empty() && GetTime() - t0 < 0.006) {
        std::string p = absPath(A.importQ.back());
        A.importQ.pop_back();
        bool wasIgnored = isIgnored(p);
        if (wasIgnored) { if (A.importQuiet) continue; unignore(p); }
        if (findRec(p)) continue;
        // what is this file? Its content hash says whether the library already knows it under another name or place.
        std::string digest, herr;
        long long hsz = 0, hmt = 0;
        bool statOk = pu::fileStat(p, hsz, hmt);
        if (!statOk) { elog::warnOnce("import:" + pu::key(p), "Skipped a file while importing, it cannot be read: " + p); continue; }
        if (!hashing::sha256File(p, digest, herr)) {
            digest.clear();
            elog::warnOnce("importhash:" + pu::key(p), "Could not compute the SHA-256 of " + p + ": " + herr + " [imported without one; a later scan will retry]");
        }
        libhash::Verdict v = libhash::classify(A.saved, p, digest, [](const std::string& q) { return pu::exists(q); }, [](const std::string& q) { return pu::key(q); });
        if (v.kind == libhash::Kind::Relocated) {
            std::string was = v.match->path;
            libhash::relocate(*v.match, p, hsz, hmt, &A.marks);
            unignore(p);
            markSave();
            ++A.importMoved;
            elog::info("Book found at a new place: \"" + v.match->title + "\" (SHA-256 " + hashing::shortId(digest) + ") moved from " + was + " to " + p + ". Reading position and bookmarks kept");
            continue;
        }
        if (v.kind == libhash::Kind::Duplicate) {
            ++A.importDup;
            elog::info("Not added: " + p + " is a copy of \"" + v.match->title + "\" (SHA-256 " + hashing::shortId(digest) + ") already in the library at " + v.match->path);
            continue;
        }
        Epub ep;
        std::string err;
        bool okLoad = false;
        try { okLoad = ep.load(p.c_str(), err, true); } catch (const std::exception& ex) { err = std::string("exception: ") + ex.what(); } catch (...) { err = "unknown exception"; }
        if (!okLoad) { elog::warnOnce("import:" + pu::key(p), "Skipped an unreadable book while importing: " + p + " | " + err + (ep.detail.empty() ? "" : " | " + ep.detail) + " | bytes=" + pu::escapeBytes(p)); continue; }
        Recent r{p, ep.title == "Untitled" ? baseName(p) : ep.title, 0, 0.0f, 0.0f};
        r.authors = ep.authors; r.series = ep.series; r.seriesNo = ep.seriesNo; r.added = now;
        r.hash = digest; r.fsize = hsz; r.fmtime = hmt; r.totalChapters = (int)ep.spine.size();
        r.totalPages = pages::total(ep.csizes);
        A.saved.push_back(r);
        ++A.importAdded;
        elog::debug("Imported \"" + r.title + "\" (" + p + "): SHA-256 " + hashing::shortId(digest) + ", " + std::to_string(r.totalChapters) + " chapter(s), " + std::to_string(r.totalPages) + " page(s)");
    }
    if (A.importQ.empty()) {
        char b[96];
        snprintf(b, sizeof b, "Added %d book%s", A.importAdded, A.importAdded == 1 ? "" : "s");
        std::string msg = b;
        if (A.importMoved) msg += ", " + std::to_string(A.importMoved) + " moved book" + (A.importMoved == 1 ? "" : "s") + " found again";
        if (A.importAdded || A.importMoved) toast(msg);
        else if (A.importDup && !A.importQuiet) toast(std::to_string(A.importDup) + " cop" + (A.importDup == 1 ? "y" : "ies") + " of books you already have, not added");
        else if (!A.importQuiet) toast("Those books are already in your library");
        if (A.importAdded || A.importMoved) saveState();
        if (A.importAdded || A.importMoved || A.importDup) elog::info("Import finished: " + std::to_string(A.importAdded) + " added, " + std::to_string(A.importMoved) + " moved, " + std::to_string(A.importDup) + " duplicate(s) skipped");
        A.importAdded = A.importMoved = A.importDup = 0;
    }
    A.dirty = true;
}
// The Books folder is picked up automatically: the one chosen in Settings, or ~/Books (plus /Books on Linux) by default.
void autoScan() {
    std::vector<std::string> dirs;
    std::string home = booksDirectory();
    if (!home.empty()) dirs.push_back(home);
    if ((plat::api()->flags & EPUBR_PLAT_SCAN_ROOT_BOOKS) && A.booksDirSetting.empty() && home != "/Books") dirs.push_back("/Books");
    for (auto& d : dirs) if (pu::isDir(d)) addFolder(d, true, A.scanSub);
}

void applyBooksPath() {
    namespace fs = std::filesystem;
    std::string p = A.setPath;
    while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.pop_back();
    size_t st = p.find_first_not_of(" \t");
    p = st == std::string::npos ? "" : p.substr(st);
    if (p.empty()) A.booksDirSetting.clear();
    else {
        if ((plat::api()->flags & EPUBR_PLAT_TILDE_HOME) && p[0] == '~' && (p.size() == 1 || p[1] == '/')) { std::string h = plat::homeDir(); if (!h.empty()) p = h + p.substr(1); }
        std::error_code ec;
        fs::path fp = fs::absolute(fs::u8path(p), ec);
        if (ec) { toast("That is not a valid folder path"); return; }
        if (fs::exists(fp, ec) && !fs::is_directory(fp, ec)) { toast("That path is a file, not a folder"); return; }
        if (!fs::exists(fp, ec)) { fs::create_directories(fp, ec); if (ec) { toast("Could not create that folder"); return; } }
        std::string norm = fp.lexically_normal().u8string();
        while (norm.size() > 1 && (norm.back() == '/' || norm.back() == '\\') && !(norm.size() == 3 && norm[1] == ':')) norm.pop_back();
        A.booksDirSetting = norm == defaultBooksDirectory() ? "" : norm;
    }
    A.setPath = booksDirectory();
    saveState();
    autoScan();
    toast(A.booksDirSetting.empty() ? "Using the default Books folder" : "Books folder changed");
    A.dirty = true;
}

void browseBooksPath() {
    std::string err, p = pickFolder(err);
    if (!p.empty()) { A.setPath = p; applyBooksPath(); }
    else if (!err.empty()) toast(err);
}

// Fonts the book uses changed (a switch, or files in the font folders): drop what was loaded and read the chapter again.
void refontBook() {
    A.fonts.clearBookFonts();
    if (A.book) openChapter(A.chap, A.lay.height > 0 ? A.scroll / A.lay.height : 0.0f);
    saveState();
}

void openFontsFolder() {
    std::string d = fontsDir(), err;
    if (d.empty()) { toast("No settings folder available"); return; }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(d), ec);
    if (!openUrl(d, err)) toast(err.empty() ? "Could not open the folder" : err);
}

void openThemesFolder() {
    std::string d = themesDir(), err;
    if (d.empty()) { toast("No settings folder available"); return; }
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(d), ec);
    if (!openUrl(d, err)) toast(err.empty() ? "Could not open the folder" : err);  // internal path, not a book link
}

void resetLibrary() {
    if (A.book) goHome();  // saves and closes the open book first
    A.importQ.clear();
    A.importAdded = 0;
    for (auto& kv : A.covers) if (kv.second.t.id) UnloadTexture(kv.second.t);
    A.covers.clear();
    A.saved.clear();
    A.marks.clear();
    A.ignored.clear();
    db::clearLibrary();
    A.marksSig.clear(); A.ignSig.clear();
    A.hsQuery.clear(); A.hVal.clear(); A.hScroll = A.hTarget = 0;
    A.menuOn = A.editOn = false; A.focus = 0;
    saveState();
    toast("Library reset");
    autoScan();  // books in the Books folder come straight back
    A.dirty = true;
}
void removeBook(const std::string& p) {
    if (Recent* r = findRec(p)) db::removeBook(*r);
    if (!isIgnored(p)) A.ignored.push_back(p);  // scans must not bring it back
    A.saved.erase(std::remove_if(A.saved.begin(), A.saved.end(), [&](const Recent& e) { return samePath(e.path, p); }), A.saved.end());
    A.marks.erase(std::remove_if(A.marks.begin(), A.marks.end(), [&](const Mark& m) { return samePath(m.path, p); }), A.marks.end());
    auto it = A.covers.find(p);
    if (it != A.covers.end()) { if (it->second.t.id) UnloadTexture(it->second.t); A.covers.erase(it); }
    fixFilter();
    saveState();
    A.dirty = true;
}
void closeMenu() { A.menuOn = false; A.menuMode = 0; A.dirty = true; }
void openMenuFor(const std::string& p, Vector2 at) { closePanel(); A.focus = 0; A.menuOn = true; A.menuMode = 0; A.menuPath = p; A.menuPos = at; A.dirty = true; }
void openEdit(const std::string& p) {
    Recent* e = findRec(p);
    if (!e) return;
    closePanel();
    A.menuOn = false;
    A.editOn = true; A.editPath = p;
    A.edCat = e->cat; A.edTags = e->tags; A.edSeries = e->series;
    char b[32] = "";
    if (e->seriesNo > 0) snprintf(b, sizeof b, "%g", e->seriesNo);
    A.edNo = b;
    A.focus = 2;
    A.dirty = true;
}
void closeEdit() { A.editOn = false; A.focus = 0; A.dirty = true; }
void commitEdit() {
    if (Recent* e = findRec(A.editPath)) {
        e->cat = trim(A.edCat);
        e->tags = joinTags(splitTags(A.edTags));
        e->series = trim(A.edSeries);
        e->seriesNo = e->series.empty() ? 0.0f : (float)atof(A.edNo.c_str());
        saveState();
        toast("Saved");
    }
    closeEdit();
    fixFilter();
}
std::string* focusStr() {
    switch (A.focus) { case 1: return &A.hsQuery; case 2: return &A.edCat; case 3: return &A.edTags; case 4: return &A.edSeries; case 5: return &A.edNo; case 6: return &A.setPath; }
    return nullptr;
}

void scrollBy(float d) {
    if (dualOn()) {  // arrows / wheel turn one page
        if (!A.pageTops.empty()) setLeft(pageIndexOf(A.scroll) + (d > 0 ? 1 : -1));
        return;
    }
    float lim = A.keyRepeat ? A.viewH * 0.9f : 1e9f;  // while a key is held, do not pile up a backlog
    A.target = std::clamp(A.target + d, std::max(0.0f, A.scroll - lim), std::min(A.maxScroll, A.scroll + lim));
    A.dirty = true;
}

void pageDown() {
    bool more = A.book && A.chap + 1 < (int)A.book->spine.size();
    if (dualOn()) {
        int n = (int)A.pageTops.size(), L = pageIndexOf(A.scroll);
        if (L + 2 >= n) { if (!A.keyRepeat && more) gotoChapter(A.chap + 1); }
        else setLeft(L + 2);
        return;
    }
    if (A.target >= A.maxScroll - 1) { if (!A.keyRepeat && more) gotoChapter(A.chap + 1); }
    else scrollBy(A.viewH * 0.9f);
}
void pageUp() {
    if (dualOn()) {
        int L = pageIndexOf(A.scroll);
        if (L <= 0) { if (!A.keyRepeat && A.chap > 0) gotoChapter(A.chap - 1, true); }
        else setLeft(std::max(0, L - 2));
        return;
    }
    if (A.target <= 1) { if (!A.keyRepeat && A.chap > 0) gotoChapter(A.chap - 1, true); }
    else scrollBy(-A.viewH * 0.9f);
}

int currentTocIndex() {
    if (!A.book) return 0;
    int best = 0;
    for (size_t i = 0; i < A.book->toc.size(); ++i) {
        if (A.book->toc[i].spine <= A.chap) best = (int)i;
        if (A.book->toc[i].spine == A.chap) break;
    }
    return best;
}

std::string chapterTitle() {
    if (!A.book) return "";
    return A.book->toc.empty() ? A.book->title : A.book->toc[currentTocIndex()].label;
}

// how far through the open chapter: 0 at its start, 1 at its end
float chapterFrac() { return A.maxScroll > 0 ? std::clamp(A.scroll / A.maxScroll, 0.0f, 1.0f) : 1.0f; }
// the page of the whole book being read, and the totals (pages.h)
pages::Where bookWhere() { return pages::at(A.pageModel, A.chap, chapterFrac()); }

float progress() {
    if (!A.book || A.cum.empty()) return 0;
    return (float)pages::at(A.pageModel, A.chap, chapterFrac()).fraction;
}

float pageStep() { return std::max(1.0f, A.viewH * 0.9f); }
int pageCount() { if (dualOn() && !A.pageTops.empty()) return (int)A.pageTops.size(); return A.maxScroll <= 0 ? 1 : (int)std::ceil(A.maxScroll / pageStep()) + 1; }
int curPage() {
    if (dualOn() && !A.pageTops.empty()) return pageIndexOf(A.scroll) + 1;
    int n = pageCount();
    if (A.scroll >= A.maxScroll - 1) return n;
    return std::min(n - 1, (int)std::floor(A.scroll / pageStep() + 0.5f) + 1);
}
void goPage(int p) {
    int n = pageCount();
    p = std::clamp(p, 1, n);
    if (dualOn() && !A.pageTops.empty()) { setLeft(p - 1); return; }
    float t = p >= n ? A.maxScroll : (p - 1) * pageStep();
    A.scroll = A.target = std::clamp(t, 0.0f, A.maxScroll);
    A.dirty = true;
}

void seekBook(float f) {
    if (!A.book || A.cum.empty()) return;
    pages::Spot sp = pages::seek(A.pageModel, f);
    int ch = std::clamp(sp.chapter0, 0, (int)A.book->spine.size() - 1);
    float within = (float)sp.frac;
    if (ch != A.chap) openChapter(ch, 0);
    A.scroll = A.target = within * A.maxScroll;
    if (dualOn()) setLeft(pageIndexOf(A.scroll));
    A.dirty = true;
}
}  // namespace app
