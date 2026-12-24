#include "app.h"
#include "locations.h"

namespace app {


// ---------------------------------------------------------------- fonts: font files in folders, like themes
// epubr's font folders, most personal first: fonts/ inside the settings folder, then the fonts that ship with the
// program (fonts/ or assets/fonts/ next to it; assets/fonts/ in the working folder when run from the source tree).
std::string fontsDir() { std::string d = configDir(); return d.empty() ? d : d + "/fonts"; }

void loadFontFolders() {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::vector<fs::path> dirs;
    auto addDir = [&](const fs::path& p) {
        if (!fs::is_directory(p, ec)) return;
        for (auto& d : dirs) if (fs::equivalent(p, d, ec)) return;
        dirs.push_back(p);
    };
    std::string fd = fontsDir();
    if (!fd.empty()) { fs::create_directories(fs::u8path(fd), ec); addDir(fs::u8path(fd)); }
    std::string where;   // bundled fonts: next to the program first, then the per-user install, then the system install
    for (auto& d : loc::resourceDirs("fonts")) { addDir(fs::u8path(d.path)); where += (where.empty() ? "" : "; ") + d.origin + " " + d.path; }
    elog::debug("Font folders (best first): " + (fd.empty() ? std::string() : "yours " + fd + "; ") + where);
    std::vector<std::string> v;
    for (auto& d : dirs) v.push_back(pu::toUtf8(d));
    fontlib::setPackedFolders(v);
}

std::string hexDecode(const std::string& in) {
    auto nib = [](char c) -> int { if (c >= '0' && c <= '9') return c - '0'; if (c >= 'A' && c <= 'F') return c - 'A' + 10; if (c >= 'a' && c <= 'f') return c - 'a' + 10; return -1; };
    if (in.size() % 2) return {};
    std::string out;
    for (size_t i = 0; i < in.size(); i += 2) { int a = nib(in[i]), b = nib(in[i + 1]); if (a < 0 || b < 0) return {}; out.push_back((char)((a << 4) | b)); }
    return out;
}
std::string iniUnescape(const std::string& in) {
    std::string out;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '\\' && i + 1 < in.size()) { char c = in[++i]; out.push_back(c == 'n' ? '\n' : c == 'r' ? '\r' : c); }
        else out.push_back(in[i]);
    }
    return out;
}
Ini parseIni(const std::string& path) {
    Ini ini; std::ifstream in(pu::toPath(path)); std::string line, section;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') { section = line.substr(1, line.size() - 2); continue; }
        size_t eq = line.find('='); if (eq == std::string::npos) continue;
        ini[section][line.substr(0, eq)] = line.substr(eq + 1);
    }
    return ini;
}
std::string iniGet(const Ini& ini, const std::string& sec, const std::string& key, const std::string& def) {
    auto a = ini.find(sec); if (a == ini.end()) return def;
    auto b = a->second.find(key); return b == a->second.end() ? def : b->second;
}
void loadLegacyState(const std::string& path) {
    std::ifstream in(pu::toPath(path)); std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f; std::stringstream ss(line); std::string x;
        while (std::getline(ss, x, '\t')) f.push_back(x);
        if (f.size() >= 4 && f[0] == "S") {
            A.fontPt = std::clamp(atoi(f[1].c_str()), 10, 48); A.theme = std::clamp(atoi(f[2].c_str()), 0, 3); A.fonts.setSans(atoi(f[3].c_str()) != 0);
            if (f.size() >= 9) { A.spacing = std::clamp(atoi(f[4].c_str()) / 100.0f, 1.2f, 2.2f); A.colIdx = std::clamp(atoi(f[5].c_str()), 0, 2); A.smooth = atoi(f[7].c_str()) != 0; A.pinBar = atoi(f[8].c_str()) != 0; if (f.size() >= 10) A.dualMode = std::clamp(atoi(f[9].c_str()), 0, 2); }
        } else if (f.size() >= 4 && f[0] == "B") {
            A.saved.push_back(Recent{f[1], f.size() > 4 ? f[4] : baseName(f[1]), atoi(f[2].c_str()), (float)atof(f[3].c_str()), f.size() > 5 ? (float)atof(f[5].c_str()) : 0.0f});
        } else if (f.size() >= 5 && f[0] == "M") A.marks.push_back(Mark{f[1], atoi(f[2].c_str()), (float)atof(f[3].c_str()), f[4]});
    }
}
bool loadIniState(const std::string& path) {
    std::ifstream check(pu::toPath(path)); std::string first; std::getline(check, first);
    if (first != "; epubr state file - version 2") return false;
    Ini ini = parseIni(path);
    auto num = [&](const std::string& k, int d) { return atoi(iniGet(ini, "settings", k, std::to_string(d)).c_str()); };
    A.fontPt = std::clamp(num("font_size", 20), 10, 48);
    {
        int ti = themeIndex(iniUnescape(iniGet(ini, "settings", "theme_name")));
        A.theme = ti >= 0 ? ti : std::clamp(num("theme", 0), 0, (int)THEMES.size() - 1);
    }
    A.bookCss = num("book_css", 1) != 0;
    A.bookFonts = num("book_fonts", 1) != 0;
    A.sysFonts = num("system_fonts", 1) != 0;
    A.packFonts = num("packed_fonts", 1) != 0;
    A.debugLog = num("debug_log", 0) != 0; elog::setDebug(A.debugLog);
    A.booksDirSetting = hexDecode(iniGet(ini, "settings", "books_dir"));
    A.scanSub = num("books_subfolders", 1) != 0;
    A.fonts.setSans(num("sans", 0) != 0);
    A.spacing = std::clamp((float)atof(iniGet(ini, "settings", "line_spacing", "1.50").c_str()), 1.2f, 2.2f);
    A.colIdx = std::clamp(num("column_width", 1), 0, 2);
    A.alignMode = std::clamp(num("text_align", 0), 0, 2); A.lineMode = std::clamp(num("line_mode", 0), 0, 1); A.smooth = num("smooth_scroll", 1) != 0;
    A.pinBar = num("pin_toolbar", 0) != 0; A.dualMode = std::clamp(num("page_layout", 2), 0, 2);
    A.sortMode = std::clamp(num("home_sort", 0), 0, 4);
    int rc = std::clamp(num("recent_count", 0), 0, 20000);
    int mc = std::clamp(num("bookmark_count", 0), 0, 10000);
    int ic = std::clamp(num("ignored_count", 0), 0, 20000);
    for (int i = 0; i < ic; ++i) { std::string pv = hexDecode(iniGet(ini, "ignored." + std::to_string(i), "path")); if (!pv.empty()) A.ignored.push_back(pv); }
    for (int i = 0; i < rc; ++i) {
        std::string sec = "recent." + std::to_string(i), pathv = hexDecode(iniGet(ini, sec, "path"));
        if (!pathv.empty()) {
            Recent r{pathv, iniUnescape(iniGet(ini, sec, "title")), atoi(iniGet(ini, sec, "chapter", "0").c_str()), (float)atof(iniGet(ini, sec, "fraction", "0").c_str()), (float)atof(iniGet(ini, sec, "progress", "0").c_str())};
            { std::string au = iniUnescape(iniGet(ini, sec, "author")); if (!au.empty()) r.authors.push_back(au); } r.cat = iniUnescape(iniGet(ini, sec, "category"));
            r.tags = iniUnescape(iniGet(ini, sec, "tags")); r.series = iniUnescape(iniGet(ini, sec, "series"));
            r.seriesNo = (float)atof(iniGet(ini, sec, "series_index", "0").c_str());
            r.last = atoll(iniGet(ini, sec, "last_read", "0").c_str()); r.added = atoll(iniGet(ini, sec, "added", "0").c_str());
            A.saved.push_back(r);
        }
    }
    for (int i = 0; i < mc; ++i) {
        std::string sec = "bookmark." + std::to_string(i), pathv = hexDecode(iniGet(ini, sec, "path"));
        if (!pathv.empty()) A.marks.push_back(Mark{pathv, atoi(iniGet(ini, sec, "chapter", "0").c_str()), (float)atof(iniGet(ini, sec, "fraction", "0").c_str()), iniUnescape(iniGet(ini, sec, "label"))});
    }
    return true;
}

// ---- the library database (SQLite): the library lives in memory, changes are written to library.db
std::string dbPath() { std::string d = configDir(); return d.empty() ? d : d + "/library.db"; }

std::map<std::string, std::string> settingsMap() {
    std::map<std::string, std::string> m;
    char b[32];
    snprintf(b, sizeof b, "%.2f", A.spacing);
    m["font_size"] = std::to_string(A.fontPt);
    m["theme_name"] = TH().name;
    m["book_css"] = A.bookCss ? "1" : "0";
    m["book_fonts"] = A.bookFonts ? "1" : "0";
    m["system_fonts"] = A.sysFonts ? "1" : "0";
    m["packed_fonts"] = A.packFonts ? "1" : "0";
    m["debug_log"] = A.debugLog ? "1" : "0";
    m["books_dir"] = A.booksDirSetting;
    m["search_provider"] = modules::setting("search.provider");
    m["books_subfolders"] = A.scanSub ? "1" : "0";
    m["sans"] = A.fonts.isSans() ? "1" : "0";
    m["line_spacing"] = b;
    m["column_width"] = std::to_string(A.colIdx);
    m["text_align"] = std::to_string(A.alignMode);
    m["line_mode"] = std::to_string(A.lineMode);
    m["smooth_scroll"] = A.smooth ? "1" : "0";
    m["pin_toolbar"] = A.pinBar ? "1" : "0";
    m["page_layout"] = std::to_string(A.dualMode);
    m["home_sort"] = std::to_string(A.sortMode);
    return m;
}
std::string flatten(const std::map<std::string, std::string>& m) { std::string s; for (auto& kv : m) s += kv.first + "=" + kv.second + "\n"; return s; }
void applySettings(const std::map<std::string, std::string>& m) {
    auto str = [&](const char* k, const char* d) { auto it = m.find(k); return it == m.end() ? std::string(d) : it->second; };
    auto num = [&](const char* k, int d) { auto it = m.find(k); return it == m.end() ? d : atoi(it->second.c_str()); };
    A.fontPt = std::clamp(num("font_size", 20), 10, 48);
    int ti = themeIndex(str("theme_name", ""));
    A.theme = ti >= 0 ? ti : 0;
    A.bookCss = num("book_css", 1) != 0;
    A.bookFonts = num("book_fonts", 1) != 0;
    A.sysFonts = num("system_fonts", 1) != 0;
    A.packFonts = num("packed_fonts", 1) != 0;
    A.debugLog = num("debug_log", 0) != 0; elog::setDebug(A.debugLog);
    A.booksDirSetting = str("books_dir", "");
    modules::setSetting("search.provider", str("search_provider", ""));
    A.scanSub = num("books_subfolders", 1) != 0;
    A.fonts.setSans(num("sans", 0) != 0);
    A.spacing = std::clamp((float)atof(str("line_spacing", "1.50").c_str()), 1.2f, 2.2f);
    A.colIdx = std::clamp(num("column_width", 1), 0, 2);
    A.alignMode = std::clamp(num("text_align", 0), 0, 2);
    A.lineMode = std::clamp(num("line_mode", 0), 0, 1);
    A.smooth = num("smooth_scroll", 1) != 0;
    A.pinBar = num("pin_toolbar", 0) != 0;
    A.dualMode = std::clamp(num("page_layout", 2), 0, 2);
    A.sortMode = std::clamp(num("home_sort", 0), 0, 4);
}
std::string recSig(const Recent& e) {
    char b[200];
    snprintf(b, sizeof b, "|%d|%.6f|%.6f|%.4f|%lld|%lld|%d|%d|%d|%lld|%lld|", e.chap, e.frac, e.prog, e.seriesNo, e.last, e.added, e.totalPages, e.lastPage, e.totalChapters, e.fsize, e.fmtime);
    std::string s = e.path + "|" + e.title + b + hashing::hex(e.hash) + "|" + e.cat + "|" + e.tags + "|" + e.series + "|";
    for (auto& a : e.authors) s += a + "\x1f";
    return s;
}
std::string marksSigOf() {
    std::string s;
    char b[64];
    for (auto& m : A.marks) { snprintf(b, sizeof b, "|%d|%.6f|%d\n", m.chap, m.frac, m.page); s += m.path + b + m.label + "\n"; }
    return s;
}
std::string ignSigOf() { std::string s; for (auto& p : A.ignored) s += p + "\n"; return s; }

// Entries saved in the wrong encoding (Windows ANSI instead of UTF-8, from older versions) are converted, and
// entries that became duplicates of each other are merged.
void repairLoadedPaths() {
    auto fix = [](std::string& p, const char* what) {
        if (pu::validUtf8(p)) return;
        std::string f = pu::repair(p);
        if (f != p) { elog::info(std::string("Converted a ") + what + " path from the ANSI code page to UTF-8: " + pu::escapeBytes(p) + " -> " + f); p = f; }
        else elog::warn(std::string("A ") + what + " path is not valid UTF-8 and could not be converted: " + pu::escapeBytes(p));
    };
    for (auto& e : A.saved) { fix(e.path, "library"); e.pkey.clear(); }
    for (auto& m : A.marks) fix(m.path, "bookmark");
    for (auto& p : A.ignored) fix(p, "ignored-book");
    fix(A.booksDirSetting, "Books folder");
    for (size_t i = 0; i < A.saved.size(); ++i)
        for (size_t j = i + 1; j < A.saved.size();) {
            if (pu::key(A.saved[i].path) != pu::key(A.saved[j].path)) { ++j; continue; }
            Recent& keep = A.saved[i]; Recent& drop = A.saved[j];
            if (drop.last > keep.last || (drop.last == keep.last && drop.prog > keep.prog)) { std::swap(drop.path, keep.path); std::swap(drop.chap, keep.chap); std::swap(drop.frac, keep.frac); std::swap(drop.prog, keep.prog); std::swap(drop.last, keep.last); }
            elog::info("Merged a duplicate library entry: " + keep.path);
            db::removeBook(drop);
            A.saved.erase(A.saved.begin() + j);
        }
}

std::tm localTm(time_t t) { return plat::localTm((long long)t); }

// One automatic backup per day (library-YYYY-MM-DD.db in the backups folder), the newest 7 are kept.
void autoBackup() {
    if (!db::isOpen() || A.saved.empty()) return;
    namespace fs = std::filesystem;
    std::string dir = configDir() + "/backups";
    std::error_code ec;
    fs::create_directories(pu::toPath(dir), ec);
    char nm[64];
    std::tm lt = localTm(time(nullptr));
    strftime(nm, sizeof nm, "library-%Y-%m-%d.db", &lt);
    std::string dest = dir + "/" + nm, err;
    if (!pu::exists(dest)) {
        if (db::exportTo(dest, err)) elog::info("Automatic backup written: " + dest);
        else elog::warn("Automatic backup failed: " + err);
    }
    std::vector<std::string> files;
    for (fs::directory_iterator it(pu::toPath(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = pu::toUtf8(it->path().filename());
        if (n.compare(0, 8, "library-") == 0 && n.size() > 3 && n.compare(n.size() - 3, 3, ".db") == 0) files.push_back(n);
    }
    std::sort(files.begin(), files.end(), std::greater<std::string>());
    for (size_t i = 7; i < files.size(); ++i) fs::remove(pu::toPath(dir + "/" + files[i]), ec);
}

std::string newestAutoBackup() {
    namespace fs = std::filesystem;
    std::string dir = configDir() + "/backups", best;
    std::error_code ec;
    for (fs::directory_iterator it(pu::toPath(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = pu::toUtf8(it->path().filename());
        if (n.compare(0, 8, "library-") == 0 && n.size() > 3 && n.compare(n.size() - 3, 3, ".db") == 0 && n > best && db::isLibraryFile(dir + "/" + n)) best = n;
    }
    return best.empty() ? best : dir + "/" + best;
}

bool openLibraryDb(bool& fresh) {
    namespace fs = std::filesystem;
    std::string path = dbPath(), err;
    fresh = !pu::exists(path);
    if (db::open(path, err)) return true;
    elog::error("Could not open the library database: " + err + " | " + path);
    std::error_code ec;
    if (!fresh) {  // keep the damaged file for inspection, then try the newest automatic backup
        char st[48];
        std::tm lt = localTm(time(nullptr));
        strftime(st, sizeof st, "%Y%m%d-%H%M%S", &lt);
        std::string bad = path + ".damaged-" + st;
        fs::rename(pu::toPath(path), pu::toPath(bad), ec);
        elog::warn("Moved the damaged database to " + bad);
        std::string bk = newestAutoBackup();
        if (!bk.empty()) {
            fs::copy_file(pu::toPath(bk), pu::toPath(path), fs::copy_options::overwrite_existing, ec);
            if (!ec && db::open(path, err)) {
                elog::warn("Restored the library from the automatic backup " + bk);
                toast("The library file was damaged; restored your latest automatic backup");
                fresh = false;
                return true;
            }
            elog::error("The automatic backup could not be used either: " + (ec ? ec.message() : err));
        }
        toast("The library file was damaged and could not be recovered; starting empty");
    }
    fresh = true;
    if (db::open(path, err)) return true;
    elog::error("Could not create a new library database: " + err);
    return false;
}

void loadFromDb() {
    db::Loaded L;
    std::string err;
    if (!db::loadAll(L, err)) { elog::error("Could not read the library database: " + err); toast("The library could not be read"); return; }
    A.saved = std::move(L.books);
    A.marks = std::move(L.marks);
    A.ignored = std::move(L.ignored);
    for (auto& e : A.saved) e.sig = recSig(e);          // what the database holds (before any path repair)
    A.marksSig = marksSigOf();
    A.ignSig = ignSigOf();
    if (!L.settings.empty()) { applySettings(L.settings); A.setSig = flatten(settingsMap()); }
    repairLoadedPaths();
}

void loadState() {
    std::string dir = configDir();
    if (dir.empty()) return;
    std::error_code mec;
    std::filesystem::create_directories(pu::toPath(dir), mec);
    A.statePath = dbPath();
    bool fresh = false;
    if (!openLibraryDb(fresh)) { A.statePath.clear(); toast("Could not open the library database; changes will not be saved"); return; }
    loadFromDb();
    if (fresh) {  // first run with the database: bring over the old state.ini / state.txt
        std::string ini = dir + "/state.ini", legacy = dir + "/state.txt";
        bool imported = false;
        if (pu::exists(ini)) {
            if (loadIniState(ini)) imported = true;
            else elog::warn("The old state file is not in a recognised format and was not imported: " + ini);
        } else if (pu::exists(legacy)) { loadLegacyState(legacy); imported = true; }
        if (imported) {
            repairLoadedPaths();
            A.setSig.clear();
            saveState();  // writes the whole library into the database
            std::string from = pu::exists(ini) ? ini : legacy;
            std::error_code ec;
            std::filesystem::rename(pu::toPath(from), pu::toPath(from + ".imported"), ec);
            elog::info("Imported " + std::to_string(A.saved.size()) + " book(s) and " + std::to_string(A.marks.size()) + " bookmark(s) from the old settings file; it was renamed to " + from + ".imported");
            toast("Your library was moved to the new database (" + std::to_string(A.saved.size()) + " books)");
        }
    }
    autoBackup();
}

void saveState() {
    if (!db::isOpen()) return;
    if (A.book) {
        float frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
        Recent* e = nullptr;
        for (auto& r : A.saved) if (samePath(r.path, A.bookPath)) { e = &r; break; }
        if (!e) {
            A.saved.push_back(Recent{A.bookPath, A.book->title, A.chap, frac, progress()});
            e = &A.saved.back();
            e->added = e->last = (long long)time(nullptr);
        }
        e->title = A.book->title; e->chap = A.chap; e->frac = frac; e->prog = progress();
        pages::Where w = bookWhere();
        e->lastPage = w.page; e->totalPages = w.totalPages; e->totalChapters = w.totalChapters;
        if (!A.book->authors.empty()) e->authors = A.book->authors;
    }
    db::Tx tx;
    bool changed = false;
    for (auto& e : A.saved) {
        std::string sg = recSig(e);
        if (e.dbId && sg == e.sig) continue;
        std::string err;
        if (db::saveBook(e, err)) { e.sig = sg; changed = true; }
        else elog::error("Could not save \"" + e.title + "\" to the library: " + err);
    }
    std::string ms = marksSigOf();
    if (ms != A.marksSig) {
        for (auto& m : A.marks) { Recent* r = findRecKey(m.path); m.bookId = r ? r->dbId : 0; }
        if (db::saveMarks(A.marks)) A.marksSig = ms;
    }
    std::string is = ignSigOf();
    if (is != A.ignSig && db::saveIgnored(A.ignored)) A.ignSig = is;
    auto sm = settingsMap();
    std::string ss = flatten(sm);
    if (ss != A.setSig && db::saveSettings(sm)) A.setSig = ss;
    if (changed) db::pruneOrphans();
}
}  // namespace app
