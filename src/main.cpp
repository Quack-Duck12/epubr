// epubr - minimal EPUB reader. raylib + stb_truetype + miniz.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <exception>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <sstream>
#include <unordered_map>
#include <map>
#include <filesystem>
#include <iomanip>
#include <ctime>

#include "raylib.h"
#include "dialog.h"
#include "doc.h"
#include "epub.h"
#include "font.h"
#include "icon_data.h"
#include "layout.h"
#include "library.h"
#include "bookfonts.h"
#include "covers.h"
#include "fontlib.h"
#include "hash.h"
#include "imgdecode.h"
#include "winscale.h"
#include "shapes.h"
#include "libhash.h"
#include "pages.h"
#include "db.h"
#include "log.h"
#include "textedit.h"
#include "pathutil.h"
#include "xml.h"

namespace {

enum Panel { P_NONE, P_TOC, P_GOTO, P_FIND, P_VIEW, P_TEXT, P_LIB, P_INFO, P_HELP, P_SET, P_COUNT };

struct Theme { Color bg, fg, dim, accent, panel; std::string name; };
const Theme BUILTIN_THEMES[4] = {
    {{251, 250, 246, 255}, {34, 34, 36, 255}, {140, 140, 136, 255}, {176, 78, 42, 255}, {240, 238, 231, 255}, "Paper"},
    {{244, 236, 216, 255}, {67, 52, 34, 255}, {150, 130, 104, 255}, {160, 82, 36, 255}, {234, 224, 198, 255}, "Sepia"},
    {{22, 24, 29, 255}, {200, 203, 211, 255}, {104, 108, 118, 255}, {224, 138, 92, 255}, {30, 33, 40, 255}, "Night"},
    {{0, 0, 0, 255}, {190, 190, 190, 255}, {110, 110, 110, 255}, {230, 160, 60, 255}, {22, 22, 22, 255}, "Black"},
};
std::vector<Theme> THEMES(BUILTIN_THEMES, BUILTIN_THEMES + 4);  // replaced by the theme files at start
const float COLEM[3] = {28.f, 34.f, 44.f};

struct Pos { int w = -1, c = 0; };
bool valid(const Pos& p) { return p.w >= 0; }
bool operator==(const Pos& a, const Pos& b) { return a.w == b.w && a.c == b.c; }
bool operator<(const Pos& a, const Pos& b) { return a.w < b.w || (a.w == b.w && a.c < b.c); }
struct Range { Pos a, b; };

struct CoverTex { Texture2D t{}; unsigned long long used = 0; };
struct TextMap { std::string txt; std::vector<uint32_t> woff; std::vector<int> wline; bool valid = false; };

struct App {
    Fonts fonts;
    Texture2D logo{};
    int readFam = 0;  // reading family while UI font is active
    std::unique_ptr<Epub> book;
    std::string bookPath, err;
    long long bookBytes = 0;
    int chap = 0;
    Chapter doc;
    Layout lay;
    std::vector<double> cum;
    double total = 1;

    float scroll = 0, target = 0, maxScroll = 0;
    int W = 0, H = 0;
    float dpi = 1;
    int fontPt = 20, theme = 0, colIdx = 1;
    float spacing = 1.5f;
    bool smooth = true, pinBar = false;
    bool debugLog = false;      // detailed (DEBUG) lines in the log
    int cursor = -1;            // the mouse cursor currently set (SetMouseCursor creates an object each call)
    int alignMode = 0;          // text alignment: 0 follow the book, 1 justify, 2 left
    int lineMode = 0;           // line spacing: 0 follow the book's line-height (spacing is the fallback), 1 always use spacing
    int dualMode = 2;  // 0 single page, 1 dual page, 2 auto (dual while fullscreen)
    bool full = false, keyRepeat = false, clickRepeat = false, holdOn = false;
    double holdNext = 0;
    Rectangle holdR{0, 0, 0, 0};
    float leftX = 0, rightX = 0, dualTop = 0, dualPageH = 0, wheelAcc = 0;
    std::vector<float> pageTops;  // dual mode: doc-y of the first line of each page
    float left = 0, colW = 0, viewH = 0, footerH = 0;
    int bodyPx = 20, uiPx = 14;

    bool dirty = true, running = true, saveFlag = false;
    Panel panel = P_NONE;
    int tocSel = 0;
    float tocScroll = 0;
    float barT = 0;
    float anchor[P_COUNT] = {};
    float pScroll = 0, pContentH = 0;
    Rectangle pRect{0, 0, 0, 0}, clipR{0, 0, 1e7f, 1e7f}, chipR{0, 0, 0, 0};

    Vector2 mouse{0, 0};
    bool mouseDown = false, click = false, hand = false, overText = false, seeking = false;
    int active = 0;
    double lastClickT = -10;
    Vector2 lastClickP{0, 0};

    bool selecting = false, selActive = false;
    Pos selA, selB;
    float chipScroll = -1;
    Vector2 chipPos{0, 0};
    TextMap tmap;

    std::string findQ;
    std::vector<Range> matches;
    int curMatch = -1;

    std::string toastMsg;
    double toastUntil = 0;
    std::function<void()> deferred;

    std::unordered_map<std::string, std::pair<int, int>> dims;
    std::unordered_map<std::string, Texture2D> imgTex;

    std::string statePath, shotPath;      // statePath: the library database
    std::string marksSig, ignSig, setSig; // what was last written to the database
    bool missScan = false;                // checking whether the library files still exist
    size_t missCursor = 0;
    int missLogged = 0;                   // missing files written to the log so far (capped)
    std::vector<Recent> saved;
    std::vector<Mark> marks;

    // home screen
    std::string hsQuery, hVal;      // search text; selected chip value ("" = all)
    int hDim = 0;                   // browse by: 0 status, 1 category, 2 tag, 3 series
    int sortMode = 0;               // 0 recent, 1 added, 2 title, 3 author, 4 progress
    int focus = 0;                  // text field with keyboard focus: 1 search, 2..5 organize fields
    bool swallowSlash = false, focusSet = false, pressed = false, rclick = false, block = false;
    // text editing (textedit.h): one editor for whichever Home / Organize / Settings field has the focus, one for the Find box
    struct Editor { textedit::State st; std::string snap; int id = -1; double act = 0; };
    Editor fieldEd, findEd;
    int fDrag = 0;                              // the field the mouse is dragging a selection in (7 = Find)
    int fClickN = 0, fClickId = 0;              // clicks in a row on one field: double-click selects a word, triple-click everything
    double fClickT = -10;
    float fClickX = 0;
    // right-click menu: over a text field (kind 1) or over text in the book (kind 2)
    bool ctxOn = false, ctxPaste = false;
    int ctxKind = 0, ctxField = 0;
    Vector2 ctxPos{0, 0};
    std::string ctxTerm;                        // the selected word or text, for "Search online"
    float hScroll = 0, hContentH = 0;
    float hTarget = 0;          // where the home screen is scrolling to (hScroll eases towards it when smooth scrolling is on)
    bool midScroll = false;     // middle button held on the home screen: scroll speed follows the distance from midOrigin
    Vector2 midOrigin{0, 0};
    bool menuOn = false, editOn = false;
    int menuMode = 0;
    std::string menuPath, editPath, edCat, edTags, edSeries, edNo;
    Vector2 menuPos{0, 0};
    std::unordered_map<std::string, CoverTex> covers;
    unsigned long long frame = 0;
    bool coverPending = false;            // covers are still being prepared on the background threads (covers.h)
    std::vector<std::pair<std::string, std::string>> coverWant, coverAhead;   // (path, title) this frame needs, and ones just off screen
    std::vector<std::string> importQ;
    int importAdded = 0, importMoved = 0, importDup = 0;   // this import: new books, books found again at a new place, copies not added
    pages::Model pageModel;               // the open book's layout-independent pages (pages.h)
    bool hashScan = false;                // background pass that computes each book's SHA-256
    bool pagesScan = false;               // background pass that fills in page and chapter totals of books never opened
    size_t pagesCursor = 0;
    size_t hashCursor = 0;
    std::unique_ptr<hashing::FileHasher> hasher;
    std::string hasherPath;
    long long hasherSize = 0, hasherMtime = 0;
    int hashedFirst = 0, hashedChanged = 0, hashFailed = 0;
    bool modalOn() const { return menuOn || editOn || linkOn || resetOn || ctxOn; }

    // settings
    std::string booksDirSetting, setPath;  // "" = default ~/Books
    bool scanSub = true, resetOn = false;
    CssCachePtr css;            // parsed stylesheets of the open book
    bool bookCss = true;        // follow the book's own formatting (its CSS)
    bool bookFonts = true;      // use the fonts embedded in the book (@font-face), when its formatting is on
    bool sysFonts = true;       // a font the book asks for but lacks: look among the installed fonts
    bool packFonts = true;      // ... then in epubr's font folders (settings folder fonts/, fonts/ and assets/fonts/ next to the program)
    int themeFirst = 0, themeSeen = -1;  // theme strip in View: first visible card, last theme shown

    // links
    int overLink = -1, pressLink = -1;
    Vector2 pressPos{0, 0};
    bool linkOn = false;                 // external-link warning dialog
    std::string linkUrl;
    struct Back { int chap; float frac; };
    std::vector<Back> back;              // where internal links were followed from

    // auto-pickup of the Books folder
    std::vector<std::string> ignored;    // removed by the user: not re-added by scans
    bool importQuiet = false;
} A;

const Theme& TH() { return THEMES[std::clamp(A.theme, 0, (int)THEMES.size() - 1)]; }
Color al(Color c, int a) { c.a = (unsigned char)a; return c; }
void defer(std::function<void()> f) { A.deferred = std::move(f); A.dirty = true; }
void markSave() { A.saveFlag = true; }
float barH() { return A.uiPx * 2.8f; }
bool dualOn() { return (A.dualMode == 1 || (A.dualMode == 2 && A.full)) && A.W >= A.bodyPx * 36; }
int pageIndexOf(float y) {
    auto& v = A.pageTops;
    if (v.empty()) return 0;
    int i = (int)(std::upper_bound(v.begin(), v.end(), y + 0.5f) - v.begin()) - 1;
    return std::clamp(i, 0, (int)v.size() - 1);
}
void setLeft(int idx) {
    if (A.pageTops.empty()) return;
    idx = std::clamp(idx, 0, (int)A.pageTops.size() - 1);
    A.scroll = A.target = A.pageTops[idx];
    A.dirty = true;
}

float progress();
float chapterFrac();
pages::Where bookWhere();
int curPage();
std::string chapterTitle();

void toast(const std::string& s) { A.toastMsg = s; A.toastUntil = GetTime() + 1.9; A.dirty = true; }

// ---------------------------------------------------------------- persistence
std::string configDir() {
    std::string d;
#ifdef _WIN32
    std::string a = pu::getenvUtf8("APPDATA");
    if (!a.empty()) d = a + "/epubr";
#else
    std::string x = pu::getenvUtf8("XDG_CONFIG_HOME"), h = pu::getenvUtf8("HOME");
    if (!x.empty()) d = x + "/epubr";
    else if (!h.empty()) d = h + "/.config/epubr";
#endif
    return d;
}

bool samePath(const std::string& a, const std::string& b) { return a == b || pu::key(a) == pu::key(b); }
Recent* findRecKey(const std::string& p) {
    std::string k = pu::key(p);
    for (auto& e : A.saved) {
        if (e.pkey.empty()) e.pkey = pu::key(e.path);
        if (e.pkey == k) return &e;
    }
    return nullptr;
}
bool isIgnored(const std::string& p) { for (auto& i : A.ignored) if (samePath(i, p)) return true; return false; }
void unignore(const std::string& p) { A.ignored.erase(std::remove_if(A.ignored.begin(), A.ignored.end(), [&](const std::string& i) { return samePath(i, p); }), A.ignored.end()); }

std::string baseName(const std::string& p) {
    size_t s = p.find_last_of("/\\");
    return s == std::string::npos ? p : p.substr(s + 1);
}

// ---------------------------------------------------------------- themes: plain text files, one per theme
std::string themesDir() { std::string d = configDir(); return d.empty() ? d : d + "/themes"; }
std::vector<std::string> themeErrors;

std::string thTrim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string thLower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
Color mixColor(Color a, Color b, float t) {
    auto m = [&](unsigned char x, unsigned char y) { return (unsigned char)std::lround(x + (y - x) * t); };
    return Color{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}
bool parseColor(const std::string& in, Color& out) {  // #RRGGBB, #RGB, #RRGGBBAA or r,g,b
    std::string v = thTrim(in);
    if (v.empty()) return false;
    if (v[0] == '#') {
        std::string h = v.substr(1);
        for (char c : h) if (!std::isxdigit((unsigned char)c)) return false;
        if (h.size() == 3) { std::string e; for (char c : h) { e += c; e += c; } h = e; }
        if (h.size() != 6 && h.size() != 8) return false;
        auto b = [&](int i) { return (unsigned char)strtol(h.substr(i, 2).c_str(), nullptr, 16); };
        out = Color{b(0), b(2), b(4), h.size() == 8 ? b(6) : (unsigned char)255};
        return true;
    }
    int n[4] = {0, 0, 0, 255}, k = 0;
    std::stringstream ss(v);
    std::string x;
    while (k < 4 && std::getline(ss, x, ',')) {
        char* e = nullptr;
        long l = strtol(x.c_str(), &e, 10);
        if (e == x.c_str() || l < 0 || l > 255) return false;
        n[k++] = (int)l;
    }
    if (k < 3) return false;
    out = Color{(unsigned char)n[0], (unsigned char)n[1], (unsigned char)n[2], (unsigned char)n[3]};
    return true;
}
bool parseThemeFile(const std::filesystem::path& p, Theme& th, std::string& err, bool* hidden = nullptr) {
    std::ifstream in(p);
    if (!in) { err = "cannot read file"; return false; }
    std::string line, name;
    Color c[5]{};
    bool has[5] = {false, false, false, false, false};
    while (std::getline(in, line)) {
        std::string l = thTrim(line);
        if (l.empty() || l[0] == '#' || l[0] == ';') continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = thLower(thTrim(l.substr(0, eq))), v = thTrim(l.substr(eq + 1));
        if (k == "name") { name = v; continue; }
        if (k == "hidden" || k == "disabled") { std::string b = thLower(v); if (hidden) *hidden = (b == "true" || b == "1" || b == "yes"); continue; }
        int slot = (k == "background" || k == "bg") ? 0 : (k == "text" || k == "fg" || k == "foreground") ? 1 : (k == "dim" || k == "muted") ? 2
                 : k == "accent" ? 3 : (k == "panel" || k == "surface") ? 4 : -1;
        if (slot < 0) continue;
        if (!parseColor(v, c[slot])) { err = "bad colour for '" + k + "'"; return false; }
        has[slot] = true;
    }
    if (hidden && *hidden) return true;  // switched off: the colours do not matter
    if (!has[0] || !has[1]) { err = "needs at least background and text"; return false; }
    c[0].a = c[1].a = 255;
    if (!has[2]) c[2] = mixColor(c[1], c[0], 0.5f);
    if (!has[3]) c[3] = Color{176, 78, 42, 255};
    if (!has[4]) c[4] = mixColor(c[0], c[1], 0.06f);
    th = Theme{c[0], c[1], c[2], c[3], c[4], name};
    return true;
}
void writeDefaultThemes(const std::filesystem::path& dir) {
    static const char* FILES[4] = {"01-paper.theme", "02-sepia.theme", "03-night.theme", "04-black.theme"};
    for (int i = 0; i < 4; ++i) {
        const Theme& t = BUILTIN_THEMES[i];
        std::ofstream o(dir / FILES[i]);
        if (!o) return;
        auto hex = [](Color c) { char b[16]; snprintf(b, sizeof b, "#%02X%02X%02X", c.r, c.g, c.b); return std::string(b); };
        o << "# epubr theme. Edit the colours, or copy this file to make your own, then press Reload in Settings.\n"
             "# Colours are #RRGGBB (also #RGB or r,g,b). Only background and text are required.\n"
             "# dim = secondary text and borders, accent = links, buttons and highlights, panel = bars and menus.\n"
             "# Themes are listed in file name order. Delete a file to remove its theme.\n"
          << "name = " << t.name << "\nbackground = " << hex(t.bg) << "\ntext = " << hex(t.fg) << "\ndim = " << hex(t.dim)
          << "\naccent = " << hex(t.accent) << "\npanel = " << hex(t.panel) << "\n";
    }
}
int themeIndex(const std::string& name) {
    if (name.empty()) return -1;
    for (size_t i = 0; i < THEMES.size(); ++i) if (thLower(THEMES[i].name) == thLower(name)) return (int)i;
    return -1;
}
std::vector<std::filesystem::path> themeFilesIn(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && thLower(it->path().extension().u8string()) == ".theme") files.push_back(it->path());
    return files;
}
// Themes come from plain .theme files. The folders, most personal first: the themes folder inside the settings
// folder, then the ones that ship with the program (themes/ or assets/themes/ next to it; assets/themes/ in the
// working folder when run from the source tree). A file in an earlier folder replaces a same-named file in a later
// one, and a file with "hidden = true" switches that theme off. The picker lists them in file name order.
void loadThemes() {
    namespace fs = std::filesystem;
    std::string cur = (A.theme >= 0 && A.theme < (int)THEMES.size()) ? THEMES[A.theme].name : "";
    themeErrors.clear();
    std::error_code ec;
    std::vector<fs::path> dirs;
    auto addDir = [&](const fs::path& p) {
        if (!fs::is_directory(p, ec)) return;
        for (auto& d : dirs) if (fs::equivalent(p, d, ec)) return;
        dirs.push_back(p);
    };
    std::string cd = themesDir();
    fs::path userDir = cd.empty() ? fs::path() : fs::u8path(cd);
    if (!cd.empty()) { fs::create_directories(userDir, ec); addDir(userDir); }
    fs::path exe = pu::toPath(pu::exeDir());
    addDir(exe / "themes");
    addDir(exe / "assets" / "themes");
    addDir(exe / ".." / "assets" / "themes");
    addDir(fs::current_path(ec) / "assets" / "themes");
    bool any = false;
    for (auto& d : dirs) if (!themeFilesIn(d).empty()) any = true;
    if (!any && !cd.empty()) { writeDefaultThemes(userDir); addDir(userDir); }  // nothing anywhere: write the built-ins as editable examples

    std::map<std::string, fs::path> byFile;  // lower-case file name -> path; the first folder to have it wins; sorted by name
    for (auto& d : dirs) for (auto& f : themeFilesIn(d)) byFile.emplace(thLower(f.filename().u8string()), f);
    std::vector<Theme> out;
    for (auto& kv : byFile) {
        const fs::path& f = kv.second;
        Theme th;
        std::string err;
        bool hide = false;
        if (!parseThemeFile(f, th, err, &hide)) { themeErrors.push_back(f.filename().u8string() + ": " + err); elog::warnOnce("theme:" + f.u8string() + err, "Theme file " + f.u8string() + " not used: " + err); continue; }
        if (hide) continue;
        if (th.name.empty()) {
            std::string st = f.stem().u8string();
            size_t k = 0;
            while (k < st.size() && (std::isdigit((unsigned char)st[k]) || st[k] == '-' || st[k] == '_' || st[k] == ' ')) ++k;
            th.name = k < st.size() ? st.substr(k) : st;
            if (!th.name.empty()) th.name[0] = (char)std::toupper((unsigned char)th.name[0]);
        }
        bool dup = false;
        for (auto& o : out) if (thLower(o.name) == thLower(th.name)) dup = true;
        if (!dup) out.push_back(th);
    }
    if (out.empty()) { out.assign(BUILTIN_THEMES, BUILTIN_THEMES + 4); themeErrors.push_back("No usable theme files found; using the built-in themes"); elog::warnOnce("theme-none", "No usable theme files were found in the theme folders: the built-in themes are used [fallback]"); }
    elog::debug("Themes loaded: " + std::to_string(out.size()) + " usable, " + std::to_string(themeErrors.size()) + " problem(s)");
    THEMES = out;
    int idx = themeIndex(cur);
    A.theme = idx >= 0 ? idx : std::clamp(A.theme, 0, (int)THEMES.size() - 1);
}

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
    fs::path exe = pu::toPath(pu::exeDir());
    addDir(exe / "fonts");
    addDir(exe / "assets" / "fonts");
    addDir(exe / ".." / "assets" / "fonts");
    addDir(fs::current_path(ec) / "assets" / "fonts");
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
using Ini = std::map<std::string, std::map<std::string, std::string>>;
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
std::string iniGet(const Ini& ini, const std::string& sec, const std::string& key, const std::string& def = "") {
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
void saveState();
int pageCount();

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

std::tm localTm(time_t t) {
    std::tm r{};
#ifdef _WIN32
    localtime_s(&r, &t);
#else
    localtime_r(&t, &r);
#endif
    return r;
}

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

// ---------------------------------------------------------------- images
const char* imageInfo(const std::string& d, int& w, int& h) {
    const unsigned char* p = (const unsigned char*)d.data();
    size_t n = d.size();
    auto be32 = [&](size_t i) { return (int)(((unsigned)p[i] << 24) | (p[i + 1] << 16) | (p[i + 2] << 8) | p[i + 3]); };
    auto le32 = [&](size_t i) { return (int)(p[i] | (p[i + 1] << 8) | (p[i + 2] << 16) | ((unsigned)p[i + 3] << 24)); };
    w = h = 0;
    if (n > 24 && !memcmp(p, "\x89PNG", 4)) { w = be32(16); h = be32(20); return ".png"; }
    if (n > 10 && !memcmp(p, "GIF8", 4)) { w = p[6] | (p[7] << 8); h = p[8] | (p[9] << 8); return ".gif"; }
    if (n > 26 && p[0] == 'B' && p[1] == 'M') { w = le32(18); h = std::abs(le32(22)); return ".bmp"; }
    if (n > 4 && p[0] == 0xFF && p[1] == 0xD8) {
        size_t i = 2;
        while (i + 9 < n) {
            if (p[i] != 0xFF) { ++i; continue; }
            int m = p[i + 1];
            if (m == 0xFF) { ++i; continue; }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                h = (p[i + 5] << 8) | p[i + 6]; w = (p[i + 7] << 8) | p[i + 8];
                return ".jpg";
            }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            i += 2 + ((p[i + 2] << 8) | p[i + 3]);
        }
    }
    return nullptr;
}

bool imgDims(const std::string& path, int& w, int& h) {
    auto it = A.dims.find(path);
    if (it != A.dims.end()) { w = it->second.first; h = it->second.second; return w > 0; }
    std::string data;
    w = h = 0;
    if (A.book && A.book->read(path, data)) imageInfo(data, w, h);
    A.dims[path] = {w, h};
    return w > 0;
}

// A picture from memory as a raylib Image, decoded by the program's own decoder (imgdecode.h) rather than raylib's, whose
// supported formats depend on how the library was built (raylib 6.x leaves JPEG out by default).
static Image loadPicture(const unsigned char* data, size_t size, std::string* why) {
    DecodedImage d;
    std::string err;
    if (!decodeImage(data, size, d, err)) { if (why) *why = err; return Image{}; }
    Image im{};
    im.data = d.pixels;
    im.width = d.width;
    im.height = d.height;
    im.mipmaps = 1;
    im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return im;
}

const Texture2D* imgTexture(const std::string& path) {
    auto it = A.imgTex.find(path);
    if (it == A.imgTex.end()) {
        Texture2D t{};
        std::string data;
        int w, h;
        if (A.book && A.book->read(path, data)) {
            if (const char* ext = imageInfo(data, w, h)) {
                std::string why;
                Image im = loadPicture((const unsigned char*)data.data(), data.size(), &why);
                if (im.data) { t = LoadTextureFromImage(im); UnloadImage(im); SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); if (!t.id) elog::warnOnce("imgtex:" + path, "Image \"" + path + "\" decoded (" + std::to_string(im.width) + "x" + std::to_string(im.height) + ") but could not be uploaded to the graphics card: the image is left out"); }
                else elog::warnOnce("imgdec:" + path, "Image \"" + path + "\" (" + std::to_string(data.size()) + " bytes, " + ext + ") could not be decoded: " + why + " [the image is left out]");
            } else elog::warnOnce("imgfmt:" + path, "Image \"" + path + "\" (" + std::to_string(data.size()) + " bytes) is not a format the reader can show (PNG, JPEG, GIF, BMP): the image is left out");
        } else if (A.book) elog::warnOnce("imgmissing:" + path, "Image \"" + path + "\" is not in the book: the image is left out");
        it = A.imgTex.emplace(path, t).first;
    }
    return it->second.id ? &it->second : nullptr;
}

void clearImages() {
    for (auto& kv : A.imgTex) if (kv.second.id) UnloadTexture(kv.second);
    A.imgTex.clear();
}

// ---------------------------------------------------------------- selection / find state
void clearSel() { A.selecting = false; A.selActive = false; A.selA = A.selB = Pos(); A.chipScroll = -1; A.dirty = true; }

void runFind(bool jump);

// ---------------------------------------------------------------- layout / navigation
void metrics() {
    A.W = GetScreenWidth();
    A.H = GetScreenHeight();
    A.dpi = std::clamp(windowScale(), 1.0f, 4.0f);
    A.bodyPx = (int)std::lround(A.fontPt * A.dpi);
    A.uiPx = (int)std::lround(14 * A.dpi);
    A.footerH = A.uiPx * 2.3f;
    A.viewH = A.H - A.footerH;
    A.colW = std::min<float>(A.W - A.bodyPx * 2.0f, A.bodyPx * COLEM[A.colIdx]);
    A.colW = std::max<float>(A.colW, A.bodyPx * 8.0f);
    A.left = std::floor((A.W - A.colW) / 2);
    if (dualOn()) {  // two facing pages
        float outer = A.bodyPx * 2.2f, gutter = A.bodyPx * 3.5f;
        A.colW = std::min<float>((A.W - 2 * outer - gutter) / 2, A.bodyPx * COLEM[A.colIdx]);
        A.colW = std::max<float>(A.colW, A.bodyPx * 8.0f);
        A.leftX = std::floor(A.W / 2.0f - gutter / 2 - A.colW);
        A.rightX = std::floor(A.W / 2.0f + gutter / 2);
        A.left = A.leftX;
        A.dualTop = A.bodyPx * 1.8f;
        A.dualPageH = std::max(A.bodyPx * 6.0f, A.viewH - A.dualTop - A.bodyPx * 2.4f);
    }
}

void relayout(float frac) {  // frac = scroll / height to preserve, or <0 to compute
    metrics();
    if (frac < 0) frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
    if (!A.book) return;
    bool dual = dualOn();
    LayoutIn in{A.colW, A.bodyPx, A.spacing, dual ? A.dualPageH * 0.95f : A.viewH * 0.9f, A.dpi,
                dual ? 0.0f : A.bodyPx * 1.2f, dual ? 0.0f : A.bodyPx * 4.0f, (uint8_t)A.alignMode, A.lineMode == 0};
    layoutChapter(A.fonts, A.doc, in, imgDims, A.lay);
    A.pageTops.clear();
    if (dual) {  // cut the chapter into pages on line boundaries
        float top = A.lay.lines.empty() ? 0.0f : A.lay.lines[0].y;  // first page starts at its first line
        A.pageTops.push_back(top);
        for (auto& ln : A.lay.lines)
            if (ln.y + ln.h > top + A.dualPageH + 0.5f && ln.y > top + 0.5f) { top = ln.y; A.pageTops.push_back(top); }
        A.maxScroll = A.pageTops.back();
        A.scroll = A.target = A.pageTops[pageIndexOf(frac * A.lay.height) & ~1];
    } else {
        A.maxScroll = std::max(0.0f, A.lay.height - A.viewH);
        A.scroll = A.target = std::clamp(frac * A.lay.height, 0.0f, A.maxScroll);
    }
    A.tmap.valid = false;
    clearSel();
    A.matches.clear();
    A.curMatch = -1;
    if (A.panel == P_FIND && !A.findQ.empty()) runFind(false);
    A.dirty = true;
}

void closePanel() {
    if (A.panel == P_FIND) { A.matches.clear(); A.curMatch = -1; }
    if (A.focus == 6) A.focus = 0;
    A.panel = P_NONE;
    A.pScroll = 0;
    A.dirty = true;
}

void openChapter(int idx, float frac = 0, const std::string& frag = "", bool end = false) {
    if (!A.book) return;
    int asked = idx;
    idx = std::clamp(idx, 0, (int)A.book->spine.size() - 1);
    if (idx != asked) elog::warn("Chapter " + std::to_string(asked + 1) + " was asked for but the book has " + std::to_string(A.book->spine.size()) + " chapter(s): opening chapter " + std::to_string(idx + 1) + " instead [clamped]");
    elog::Op op("open chapter", std::to_string(idx + 1) + "/" + std::to_string(A.book->spine.size()) + " \"" + A.book->spine[idx] + "\" frac=" + std::to_string(frac) + (frag.empty() ? std::string() : " fragment=#" + frag), true);
    A.chap = idx;
    std::string html;
    if (!A.book->read(A.book->spine[idx], html)) {
        elog::error("Chapter " + std::to_string(idx + 1) + " \"" + A.book->spine[idx] + "\" could not be read from the archive (damaged zip entry?): showing an empty page");
        toast("This chapter could not be read");
    }
    size_t sl = A.book->spine[idx].rfind('/');
    if (!A.css) A.css = makeCssCache();
    DocEnv env;
    env.read = [](const std::string& p, std::string& out) { return A.book && A.book->read(p, out); };
    env.css = A.css.get();
    env.useBookCss = A.bookCss;
    bookfonts::attach(env, A.book.get(), A.fonts, &A.bookFonts, &A.sysFonts, &A.packFonts);
    try {
        parseChapter(html, sl == std::string::npos ? "" : A.book->spine[idx].substr(0, sl), A.doc, env);
        bookfonts::noteChapter(A.fonts, A.doc, idx + 1, A.book->spine[idx]);
        op.debug("parsed: " + std::to_string(A.doc.blocks.size()) + " blocks, " + std::to_string(A.doc.links.size()) + " links, " + std::to_string(A.doc.anchors.size()) + " anchors");
        if (A.doc.blocks.empty() && html.size() > 200) op.warn("chapter markup is " + std::to_string(html.size()) + " bytes but produced no blocks: the page will be blank");
    } catch (const std::exception& ex) {
        op.fail(std::string("could not format the chapter: ") + ex.what(), "showing an empty page");
        A.doc = Chapter();
        toast("This chapter could not be formatted");
    }
    clearImages();
    relayout(frac);
    if (!frag.empty() && !A.doc.anchors.count(frag)) op.warn("link target #" + frag + " is not in this chapter: staying at the top");
    if (!frag.empty()) {
        auto it = A.doc.anchors.find(frag);
        if (it != A.doc.anchors.end() && it->second < (int)A.lay.blockY.size()) {
            if (dualOn()) setLeft(pageIndexOf(A.lay.blockY[it->second]) & ~1);
            else A.scroll = A.target = std::clamp(A.lay.blockY[it->second] - A.bodyPx, 0.0f, A.maxScroll);
        }
    }
    if (end) {
        if (dualOn()) setLeft(((int)A.pageTops.size() - 1) & ~1);
        else A.scroll = A.target = A.maxScroll;
    }
    A.dirty = true;
    op.done("height=" + std::to_string((int)A.lay.height) + "px, " + std::to_string(std::max(1, (int)std::ceil(A.lay.height / std::max(1.0f, A.viewH)))) + " screen(s) of " + std::to_string((int)A.viewH) + "px");
}

void gotoChapter(int idx, bool end = false) {
    if (!A.book || idx < 0 || idx >= (int)A.book->spine.size()) return;
    openChapter(idx, 0, "", end);
    saveState();
}

bool openBookImpl(const std::string& argPath) {
    std::string path = pu::absolute(argPath);
    elog::Op op("open book", "path=" + path);
    if (!pu::exists(path)) {  // a path saved in the wrong encoding by an older version: try its converted form
        std::string fixed = pu::repair(path);
        if (fixed != path && pu::exists(fixed)) { op.warn("the saved path does not exist as stored; using its converted form " + pu::escapeBytes(path) + " -> " + fixed + " [fallback]"); path = fixed; }
        else op.warn("the file does not exist at " + path + (fixed != path ? " nor as " + fixed : std::string()));
    }
    // Which book is this? A file already in the library keeps its record; a new path is matched by content (SHA-256),
    // so a moved or renamed book continues where it was and a copy does not become a second record.
    std::string digest;
    long long fsz = 0, fmt = 0;
    bool statOk = pu::fileStat(path, fsz, fmt);
    {
        Recent* known = findRecKey(path);
        if (statOk && (!known || libhash::needsHash(*known, fsz, fmt))) {
            std::string herr;
            if (!hashing::sha256File(path, digest, herr)) { op.warn("could not compute the SHA-256 of the file: " + herr + " [continuing without a content hash]"); digest.clear(); }
            else op.debug("SHA-256 " + hashing::shortId(digest) + " (" + std::to_string(fsz) + " bytes)");
        }
        if (!known && digest.size() == 32) {
            libhash::Verdict v = libhash::classify(A.saved, path, digest, [](const std::string& q) { return pu::exists(q); }, [](const std::string& q) { return pu::key(q); });
            if (v.kind == libhash::Kind::Relocated) {
                op.info("this file is the library book \"" + v.match->title + "\" (SHA-256 " + hashing::shortId(digest) + ") that was at " + v.match->path + ": record moved here, position and bookmarks kept");
                libhash::relocate(*v.match, path, fsz, fmt, &A.marks);
                unignore(path);
                markSave();
            } else if (v.kind == libhash::Kind::Duplicate) {
                op.info("this file is a copy of the library book \"" + v.match->title + "\" (SHA-256 " + hashing::shortId(digest) + ") at " + v.match->path + ": opening that one, no second record made");
                toast("Same book as in your library: opened that copy");
                path = v.match->path;
                statOk = pu::fileStat(path, fsz, fmt);
                digest = v.match->hash;
            }
        }
    }
    auto nb = std::make_unique<Epub>();
    std::string err;
    bool loaded = false;
    try { loaded = nb->load(path.c_str(), err); }
    catch (const std::exception& ex) { err = "Could not read this EPUB"; nb->detail = std::string("exception: ") + ex.what(); }
    catch (...) { err = "Could not read this EPUB"; nb->detail = "unknown exception"; }
    if (!loaded) {
        std::string why;
        bool ex = pu::exists(path, &why);
        op.fail(err + " | path=" + path + " | bytes=" + pu::escapeBytes(path) + " | utf8=" + (pu::validUtf8(path) ? "valid" : "INVALID") +
                " | exists=" + (ex ? "yes" : "no (" + why + ")") + (nb->detail.empty() ? "" : " | " + nb->detail), "book not opened");
        A.err = err + ": " + path;
        toast(err);
        A.dirty = true;
        return false;
    }
    saveState();
    clearImages();
    A.dims.clear();
    A.err.clear();
    if (A.book) bookfonts::summarize(A.fonts);   // the book being left: what its embedded fonts did
    A.book = std::move(nb);
    elog::setContext("book \"" + A.book->title + "\"");
    for (const char* k : {"bookfont:", "bookfont-idle:", "fontfb:", "extfam:", "extfont:", "uid-", "cssfam:"}) elog::clearOnce(k);
    A.bookPath = path;
    A.bookBytes = pu::fileSize(path);
    A.pageModel = pages::build(A.book->csizes);
    A.cum.clear();
    A.total = 0;
    for (size_t i = 0; i < A.pageModel.per.size(); ++i) { A.cum.push_back((double)A.pageModel.before[i]); A.total += A.pageModel.per[i]; }
    elog::debug("Pages: " + std::to_string((long long)A.total) + " in " + std::to_string(A.pageModel.per.size()) + " chapter(s) (1024 archive bytes each, minimum one per chapter)");
    int ch = 0;
    float frac = 0;
    {
        long long now = (long long)time(nullptr);
        Recent* e = findRecKey(path);
        if (e && e->path != path) { e->path = path; e->pkey.clear(); }   // same file, spelled differently: use the real spelling
        if (!e) {
            unignore(path);
            A.saved.push_back(Recent{path, A.book->title, 0, 0.0f, 0.0f});
            e = &A.saved.back();
            op.debug("new library entry for this book");
            e->added = now;
            e->series = A.book->series; e->seriesNo = A.book->seriesNo;
        }
        if (!A.book->authors.empty()) e->authors = A.book->authors;
        e->last = now;
        e->totalChapters = (int)A.book->spine.size();
        e->totalPages = (int)A.pageModel.total;
        if (statOk && digest.size() == 32) {
            std::string old = e->hash;
            libhash::HashChange c = libhash::applyHash(*e, digest, fsz, fmt);
            if (c == libhash::HashChange::Changed) op.warn("the file's content changed since it was last hashed (SHA-256 " + hashing::shortId(old) + " -> " + hashing::shortId(digest) + "): same record, position and bookmarks kept");
            else if (c == libhash::HashChange::First) op.debug("first SHA-256 stored for this book");
        }
        ch = e->chap; frac = e->frac;
        op.debug("library entry: " + std::string(e->added == now ? "new" : "known") + ", resuming at chapter " + std::to_string(ch + 1) + " frac " + std::to_string(frac));
    }
    A.focus = 0; A.menuOn = A.editOn = A.linkOn = false;
    A.back.clear();
    A.css.reset();
    A.fonts.clearBookFonts();  // the new book brings its own fonts
    closePanel();
    A.findQ.clear();
    A.lay.height = 0;
    SetWindowTitle((A.book->title + " - epubr").c_str());
    openChapter(ch, frac);
    saveState();
    op.done("\"" + A.book->title + "\" chapter " + std::to_string(A.chap + 1) + "/" + std::to_string(A.book->spine.size()) + ", " + std::to_string(A.bookBytes) + " bytes");
    return true;
}

// Opening a book is the one action that starts from an arbitrary file: whatever goes wrong inside (an exception from a
// filesystem call, memory, a damaged archive) ends in a message and a log entry, never in a closed program.
bool openBook(const std::string& argPath) {
    elog::crumb("openBook " + argPath);
    try { return openBookImpl(argPath); }
    catch (const std::exception& ex) {
        elog::error("Opening \"" + argPath + "\" failed with an exception: " + ex.what() + " | last steps: " + elog::crumbs());
        toast("This book could not be opened; details are in the log");
    } catch (...) {
        elog::error("Opening \"" + argPath + "\" failed with an unknown exception | last steps: " + elog::crumbs());
        toast("This book could not be opened; details are in the log");
    }
    return false;
}

void openDialog() {
    std::string err;
    std::string p = pickEpub(err);
    if (!p.empty()) openBook(p);
    else if (!err.empty()) toast(err);
    A.dirty = true;
}

std::string defaultBooksDirectory() {
#ifdef _WIN32
    std::string home = pu::getenvUtf8("USERPROFILE");
#else
    std::string home = pu::getenvUtf8("HOME");
#endif
    return home.empty() ? std::string() : home + "/Books";
}
std::string booksDirectory() { return A.booksDirSetting.empty() ? defaultBooksDirectory() : A.booksDirSetting; }
std::string uniqueBookDestination(const std::string& source) {
    namespace fs = std::filesystem;
    std::string dir = booksDirectory(); if (dir.empty()) return {};
    std::error_code ec; fs::create_directories(fs::u8path(dir), ec); if (ec) return {};
    fs::path src = fs::u8path(source), destDir = fs::u8path(dir), candidate = destDir / src.filename();
    if (!fs::exists(candidate, ec)) return candidate.u8string();
    std::string stem = src.stem().u8string(), ext = src.extension().u8string();
    for (int i = 2; i < 10000; ++i) {
        candidate = destDir / fs::u8path(stem + " (" + std::to_string(i) + ")" + ext);
        if (!fs::exists(candidate, ec)) return candidate.u8string();
    }
    return {};
}
void putCurrentBookInBooks(bool moveFile) {
    if (!A.book || A.bookPath.empty()) return;
    if (moveFile && !confirmMoveBook()) return;
    namespace fs = std::filesystem;
    std::string oldPath = A.bookPath, destPath = uniqueBookDestination(oldPath);
    if (destPath.empty()) { toast("Could not create your Books folder"); return; }
    std::error_code ec;
    fs::copy_file(fs::u8path(oldPath), fs::u8path(destPath), fs::copy_options::none, ec);
    if (ec) { toast("Could not copy book: " + ec.message()); return; }
    if (moveFile) {
        fs::remove(fs::u8path(oldPath), ec);
        if (ec) { std::error_code ec2; fs::remove(fs::u8path(destPath), ec2); toast("Copied, but could not remove original: " + ec.message()); return; }
    }
    saveState();
    for (auto& e : A.saved) if (samePath(e.path, oldPath)) { e.path = destPath; e.pkey.clear(); }
    for (auto& m : A.marks) if (samePath(m.path, oldPath)) m.path = destPath;
    A.book.reset();
    if (openBook(destPath)) { saveState(); toast(moveFile ? "Book moved to your Books folder" : "Book copied to your Books folder"); }
    else toast("Book was copied, but could not be reopened");
}
void exportBackupTo(const std::string& dest) {
    saveState();
    std::string err;
    if (db::exportTo(dest, err)) { elog::info("Backup exported to " + dest); toast("Backup exported"); }
    else { elog::error("Backup export failed: " + err); toast("Backup export failed: " + err); }
}
void exportBackup() {
    std::string err, dest = saveBackupFile(err);
    if (dest.empty()) { if (!err.empty()) toast(err); return; }
    exportBackupTo(dest);
}
void restoreBackupFrom(const std::string& src) {
    bool isDb = db::isLibraryFile(src);
    bool isIni = false;
    if (!isDb) { std::ifstream in(pu::toPath(src)); std::string header; std::getline(in, header); isIni = header == "; epubr state file - version 2"; }
    if (!isDb && !isIni) { toast("This is not a supported epubr backup"); return; }
    std::string currentPath = A.book ? A.bookPath : std::string();
    saveState();
    {  // a safety copy of what is there now
        std::string dir = configDir() + "/backups", e2;
        std::error_code mk;
        std::filesystem::create_directories(pu::toPath(dir), mk);
        if (!db::exportTo(dir + "/before-restore.db", e2)) elog::warn("Could not write the safety copy before restoring: " + e2);
    }
    A.book.reset(); A.css.reset(); A.fonts.clearBookFonts(); A.saved.clear(); A.marks.clear(); A.ignored.clear(); A.covers.clear();
    A.fontPt = 20; A.theme = 0; A.fonts.setSans(false); A.spacing = 1.5f; A.colIdx = 1; A.booksDirSetting.clear(); A.scanSub = true;
    A.alignMode = 0; A.lineMode = 0; A.smooth = true; A.pinBar = false; A.dualMode = 2;
    if (isDb) {
        db::close();
        std::error_code ec;
        std::filesystem::copy_file(pu::toPath(src), pu::toPath(A.statePath), std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) { elog::error("Backup restore failed: " + ec.message()); toast("Backup restore failed: " + ec.message()); }
        std::filesystem::remove(pu::toPath(A.statePath + "-journal"), ec);
        bool fresh = false;
        if (!openLibraryDb(fresh)) { toast("Could not open the restored library"); return; }
        loadFromDb();
    } else {  // an old state.ini backup: read it and write it into the database
        db::clearLibrary();
        A.marksSig.clear(); A.ignSig.clear(); A.setSig.clear();
        if (!loadIniState(src)) { toast("This is not a supported epubr backup"); return; }
        repairLoadedPaths();
        saveState();
    }
    elog::info("Library restored from " + src + " (" + std::to_string(A.saved.size()) + " books)");
    A.missScan = true; A.missCursor = 0;
    if (!currentPath.empty()) openBook(currentPath);
    A.dirty = true;
    saveState();
    toast("Backup restored");
}
void restoreBackup() {
    std::string err, src = pickBackupFile(err);
    if (src.empty()) { if (!err.empty()) toast(err); return; }
    restoreBackupFrom(src);
}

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
    A.css.reset();
    bookfonts::summarize(A.fonts);
    A.fonts.clearBookFonts();
    elog::info("Book closed" + (A.book ? " \"" + A.book->title + "\"" : std::string()));
    elog::setContext("");
    SetWindowTitle("epubr");
    A.dirty = true;
}
void addFolder(const std::string& dir, bool quiet = false, bool recursive = true) {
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
#ifndef _WIN32
    if (A.booksDirSetting.empty() && home != "/Books") dirs.push_back("/Books");
#endif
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
#ifndef _WIN32
        if (p[0] == '~' && (p.size() == 1 || p[1] == '/')) if (const char* h = getenv("HOME")) p = std::string(h) + p.substr(1);
#endif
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

// ---------------------------------------------------------------- text map, hit testing, copy
// Small-caps pieces are stored in their original case and drawn as capitals; measure what is drawn.
float measureWord(const Word& w, size_t bytes) {
    const char* s = A.lay.pool.data() + w.off;
    if (w.style & ST_UC) { std::string u = mapCase(s, bytes, 1); return A.fonts.measure(u.data(), u.size(), w.style, w.px, w.fam); }
    return A.fonts.measure(s, bytes, w.style, w.px, w.fam);
}
float wordW(const Word& w) { return measureWord(w, w.len); }
float prefixW(const Word& w, int bytes) { return measureWord(w, (size_t)bytes); }

void ensureMap() {
    if (A.tmap.valid) return;
    auto& M = A.tmap;
    auto& L = A.lay;
    M.txt.clear();
    M.woff.assign(L.words.size(), 0);
    M.wline.assign(L.words.size(), 0);
    bool first = true, para = false;
    float prevEnd = 0, prevBottom = -1e9f;
    for (size_t li = 0; li < L.lines.size(); ++li) {
        const Line& ln = L.lines[li];
        if (ln.kind != 0) { para = true; continue; }
        for (uint32_t i = ln.w0; i < ln.w0 + ln.n; ++i) {
            const Word& w = L.words[i];
            if (!first) {
                if (i == ln.w0) M.txt += (para || ln.y - prevBottom > 1.0f) ? '\n' : ' ';
                else if (w.x - prevEnd > 1.0f) M.txt += ' ';
            }
            M.woff[i] = (uint32_t)M.txt.size();
            M.wline[i] = (int)li;
            M.txt.append(L.pool.data() + w.off, w.len);
            prevEnd = w.x + wordW(w);
            first = false;
        }
        prevBottom = ln.y + ln.h;
        para = false;
    }
    M.valid = true;
}

int charAt(const Word& w, float rel) {
    const char* s = A.lay.pool.data() + w.off;
    const char* p = s;
    const char* e = s + w.len;
    float acc = 0;
    while (p < e) {
        const char* q = p;
        uint32_t cp = u8next(q, e);
        float a = A.fonts.adv(w.style, w.px, (w.style & ST_UC) ? upperCp(cp) : cp, w.fam);
        if (rel < acc + a * 0.5f) return (int)(p - s);
        acc += a;
        p = q;
    }
    return (int)w.len;
}

Pos posInLine(const Line& ln, float dx) {
    auto& L = A.lay;
    int first = (int)ln.w0, last = (int)ln.w0 + ln.n - 1;
    if (dx <= L.words[first].x) return Pos{first, 0};
    for (int i = first; i <= last; ++i) {
        const Word& w = L.words[i];
        if (dx < w.x + wordW(w)) return Pos{i, charAt(w, dx - w.x)};
        if (i < last && dx < L.words[i + 1].x) return Pos{i, (int)w.len};
    }
    return Pos{last, (int)L.words[last].len};
}

bool screenToDoc(Vector2 m, float& dx, float& dy, bool nearest) {
    if (!dualOn() || A.pageTops.empty()) { dx = m.x - A.left; dy = m.y + A.scroll; return true; }
    int n = (int)A.pageTops.size(), p0 = pageIndexOf(A.scroll), k = m.x < A.W / 2.0f ? 0 : 1;
    if (p0 + k >= n) { if (!nearest) return false; k = 0; }
    dx = m.x - (k == 0 ? A.leftX : A.rightX);
    dy = m.y - A.dualTop + A.pageTops[p0 + k];
    return true;
}

// mode 0: only over text; 2: nearest text line (for drags)
Pos hitPos(Vector2 m, int mode) {
    auto& L = A.lay;
    if (L.lines.empty()) return Pos();
    float dx, dy;
    if (!screenToDoc(m, dx, dy, mode == 2)) return Pos();
    auto it = std::lower_bound(L.lines.begin(), L.lines.end(), dy, [](const Line& l, float y) { return l.y + l.h < y; });
    int n = (int)L.lines.size();
    int li = std::min((int)(it - L.lines.begin()), n - 1);
    if (L.lines[li].kind != 0) {
        if (mode == 0) return Pos();
        int f = li;
        while (f < n && L.lines[f].kind != 0) ++f;
        int b = li;
        while (b >= 0 && L.lines[b].kind != 0) --b;
        if (f < n) li = f; else if (b >= 0) li = b; else return Pos();
    }
    const Line& ln = L.lines[li];
    if (ln.n == 0) return Pos();
    if (mode == 0) {
        if (dy < ln.y) return Pos();
        const Word& fw = L.words[ln.w0];
        const Word& lw = L.words[ln.w0 + ln.n - 1];
        if (dx < fw.x - 2 || dx > lw.x + wordW(lw) + 2) return Pos();
    }
    return posInLine(ln, dx);
}

// link index under the mouse, or -1. Exact word hit, so gaps and margins are not links.
int linkAt(Vector2 m) {
    if (A.doc.links.empty()) return -1;
    float dx, dy;
    if (!screenToDoc(m, dx, dy, false)) return -1;
    Pos p = hitPos(m, 0);
    if (!valid(p) || p.w >= (int)A.lay.words.size()) return -1;
    const Word& w = A.lay.words[p.w];
    if (w.link >= 0 && dx >= w.x - 1 && dx <= w.x + wordW(w) + 1) return w.link;
    // the gap between two words of the same link counts too (it is underlined)
    if (dx > w.x && p.w + 1 < (int)A.lay.words.size()) {
        const Word& n = A.lay.words[p.w + 1];
        if (n.x > w.x && n.link >= 0 && n.link == w.link && dx <= n.x + 1) return n.link;
    }
    if (dx < w.x && p.w > 0) {
        const Word& b = A.lay.words[p.w - 1];
        if (b.x < w.x && b.link >= 0 && b.link == w.link && dx >= b.x + wordW(b) - 1) return b.link;
    }
    return -1;
}

void goBack() {
    if (!A.book || A.back.empty()) return;
    auto b = A.back.back();
    A.back.pop_back();
    openChapter(b.chap, b.frac);
    saveState();
}

void followLink(int li) {
    if (!A.book || li < 0 || li >= (int)A.doc.links.size()) return;
    const std::string href = A.doc.links[li];
    size_t colon = href.find(':'), stop = href.find_first_of("/?#");
    bool scheme = colon != std::string::npos && colon > 0 && (stop == std::string::npos || colon < stop);
    for (size_t i = 0; scheme && i < colon; ++i) if (!std::isalnum((unsigned char)href[i]) && href[i] != '+' && href[i] != '-' && href[i] != '.') scheme = false;
    if (scheme) {  // external: ask first
        std::string sch = lc(href.substr(0, colon));
        bool ctl = false;
        for (unsigned char c : href) if (c < 0x20 || c == 0x7F) ctl = true;
        if ((sch == "http" || sch == "https" || sch == "mailto") && !ctl) { A.linkUrl = href; A.linkOn = true; A.dirty = true; }
        else { elog::warn("A link in the book was not opened: scheme \"" + sch + "\"" + (ctl ? " (contains control characters)" : "") + ": " + (href.size() > 120 ? href.substr(0, 120) + "..." : href)); toast("This kind of link can't be opened"); }
        return;
    }
    std::string frag = fragOf(href);
    int idx = A.chap;
    if (!href.empty() && href[0] != '#' && href[0] != '?') {
        const std::string& cur = A.book->spine[A.chap];
        size_t sl = cur.rfind('/');
        std::string target = resolvePath(sl == std::string::npos ? "" : cur.substr(0, sl), href);
        idx = -1;
        for (size_t i = 0; i < A.book->spine.size(); ++i) if (A.book->spine[i] == target) { idx = (int)i; break; }
        if (idx < 0) { elog::warn("Link \"" + href + "\" in chapter " + std::to_string(A.chap + 1) + " resolves to \"" + target + "\", which is not a spine item of this book: not followed"); toast("That link points outside the book's reading order"); return; }
    }
    if (idx == A.chap && frag.empty()) return;
    A.back.push_back({A.chap, A.lay.height > 0 ? A.scroll / A.lay.height : 0.0f});
    if (A.back.size() > 50) A.back.erase(A.back.begin());
    openChapter(idx, 0, frag);
    saveState();
    toast("Backspace to go back");
}

void wordAt(Pos p, Pos& a, Pos& b) {
    const Word& w = A.lay.words[p.w];
    const char* s = A.lay.pool.data() + w.off;
    int st = 0, en = w.len;
    auto U = [&](int i) { return (unsigned char)s[i]; };
    for (;;) {  // leading punctuation
        if (st >= en) break;
        if (U(st) < 0x80 && ispunct(U(st))) { ++st; continue; }
        if (U(st) == 0xE2 && en - st >= 3 && U(st + 1) == 0x80) { st += 3; continue; }
        if (U(st) == 0xC2 && en - st >= 2 && (U(st + 1) == 0xAB || U(st + 1) == 0xBB)) { st += 2; continue; }
        break;
    }
    while (en > st) {  // trailing punctuation
        if (U(en - 1) < 0x80 && ispunct(U(en - 1))) { --en; continue; }
        if (en - st >= 3 && U(en - 3) == 0xE2 && U(en - 2) == 0x80) { en -= 3; continue; }
        if (en - st >= 2 && U(en - 2) == 0xC2 && (U(en - 1) == 0xAB || U(en - 1) == 0xBB)) { en -= 2; continue; }
        break;
    }
    if (st >= en) { st = 0; en = w.len; }
    a = Pos{p.w, st};
    b = Pos{p.w, en};
}

void selectAll() {
    if (A.lay.words.empty()) return;
    A.selA = Pos{0, 0};
    A.selB = Pos{(int)A.lay.words.size() - 1, (int)A.lay.words.back().len};
    A.selActive = true;
    A.selecting = false;
    A.chipScroll = -1;
    A.dirty = true;
}

std::string selectedText() {
    if (!A.selActive) return "";
    ensureMap();
    Pos a = A.selA, b = A.selB;
    if (b < a) std::swap(a, b);
    if (a.w < 0 || b.w < 0 || a.w >= (int)A.tmap.woff.size() || b.w >= (int)A.tmap.woff.size()) return "";
    size_t s = A.tmap.woff[a.w] + a.c, e = A.tmap.woff[b.w] + b.c;
    if (e > s && e <= A.tmap.txt.size()) return A.tmap.txt.substr(s, e - s);
    return "";
}

void copySel() {
    std::string t = selectedText();
    if (t.empty()) return;
    SetClipboardText(t.c_str());
    toast("Copied " + std::to_string(t.size() > 999 ? (t.size() / 1000) : t.size()) + (t.size() > 999 ? "k characters" : " characters"));
}

// ---------------------------------------------------------------- find
Pos offToPos(size_t off, bool isEnd) {
    auto& wo = A.tmap.woff;
    size_t o = isEnd && off > 0 ? off - 1 : off;
    int w = (int)(std::upper_bound(wo.begin(), wo.end(), (uint32_t)o) - wo.begin()) - 1;
    if (w < 0) w = 0;
    int c = (int)(isEnd ? off - wo[w] : o - wo[w]);
    c = std::clamp(c, 0, (int)A.lay.words[w].len);
    return Pos{w, c};
}

void showMatch(int i) {
    if (i < 0 || i >= (int)A.matches.size()) return;
    int li = A.tmap.wline[A.matches[i].a.w];
    float y = A.lay.lines[li].y;
    if (dualOn()) {
        int p = pageIndexOf(y), L = pageIndexOf(A.scroll);
        if (p != L && p != L + 1) setLeft(p & ~1);
        return;
    }
    if (y > A.scroll + A.bodyPx && y < A.scroll + A.viewH - A.bodyPx * 3) return;
    A.target = std::clamp(y - A.viewH * 0.33f, 0.0f, A.maxScroll);
    A.dirty = true;
}

void runFind(bool jump) {
    A.matches.clear();
    A.curMatch = -1;
    A.dirty = true;
    if (!A.book || A.findQ.empty() || A.lay.words.empty()) return;
    ensureMap();
    std::string hay = A.tmap.txt, q = A.findQ;
    for (char& c : hay) { if (c == '\n') c = ' '; else if ((unsigned char)c < 128) c = (char)tolower((unsigned char)c); }
    for (char& c : q) if ((unsigned char)c < 128) c = (char)tolower((unsigned char)c);
    size_t pos = 0;
    while ((pos = hay.find(q, pos)) != std::string::npos) {
        A.matches.push_back(Range{offToPos(pos, false), offToPos(pos + q.size(), true)});
        pos += q.size();
        if (A.matches.size() > 20000) break;
    }
    if (A.matches.empty()) return;
    int cur = 0;
    for (size_t i = 0; i < A.matches.size(); ++i)
        if (A.lay.lines[A.tmap.wline[A.matches[i].a.w]].y >= A.scroll - 1) { cur = (int)i; break; }
    A.curMatch = cur;
    if (jump) showMatch(cur);
}

void stepMatch(int dir) {
    int n = (int)A.matches.size();
    if (!n) return;
    A.curMatch = (A.curMatch + dir + n) % n;
    showMatch(A.curMatch);
    A.dirty = true;
}

// ---------------------------------------------------------------- bookmarks
void addMark() {
    if (!A.book) return;
    float frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
    for (auto& m : A.marks)
        if (samePath(m.path, A.bookPath) && m.chap == A.chap && std::fabs(m.frac - frac) < 0.02f) { toast("Already bookmarked here"); return; }
    char buf[32];
    snprintf(buf, sizeof buf, "  p.%d", curPage());
    A.marks.insert(A.marks.begin(), Mark{A.bookPath, A.chap, frac, chapterTitle() + buf, curPage()});
    saveState();
    toast("Bookmark saved");
}

// ---------------------------------------------------------------- panels open/close
int tocPanelW() { return (int)std::min<float>(A.W * 0.92f, A.uiPx * 31.0f); }
float tocHead() { return A.uiPx * 3.2f; }
float tocRow() { return A.uiPx * 2.3f; }

void tocEnsureVisible() {
    float view = A.H - barH() - tocHead();
    float top = A.tocSel * tocRow(), bot = top + tocRow();
    if (top < A.tocScroll) A.tocScroll = top;
    if (bot > A.tocScroll + view) A.tocScroll = bot - view;
}
void tocClamp() {
    float maxS = std::max(0.0f, A.book->toc.size() * tocRow() - (A.H - barH() - tocHead()));
    A.tocScroll = std::clamp(A.tocScroll, 0.0f, maxS);
}
void openPanel(Panel p) {
    if (!A.book && (p == P_TOC || p == P_GOTO || p == P_FIND || p == P_INFO)) return;
    closePanel();
    A.panel = p;
    A.pScroll = 0;
    if (p == P_TOC) { A.tocSel = currentTocIndex(); A.tocScroll = 0; tocEnsureVisible(); tocClamp(); }
    if (p == P_FIND && !A.findQ.empty()) { textedit::selectAll(A.findEd.st, A.findQ); A.findEd.id = 7; A.findEd.snap = A.findQ; runFind(true); }   // the old search is selected: typing replaces it
    if (p == P_SET) { A.setPath = booksDirectory(); loadThemes(); }
    A.dirty = true;
}
void togglePanel(Panel p) { if (A.panel == p) closePanel(); else openPanel(p); }

void changeSize(int pt) {
    A.fontPt = std::clamp(pt, 10, 48);
    relayout(-1);
    saveState();
}

// ---------------------------------------------------------------- drawing helpers
void fill(float x, float y, float w, float h, Color c) { DrawRectangleRec(Rectangle{x, y, w, h}, c); }


float baselineIn(float y, float h, int style, int px) {
    float asc = A.fonts.ascent(style, px), desc = A.fonts.descent(style, px);
    return y + (h - (asc + desc)) / 2 + asc;
}
void text(const std::string& s, float x, float baseline, int style, int px, Color c) {
    A.fonts.draw(s.data(), s.size(), x, baseline, style, px, c);
}
float textW(const std::string& s, int style, int px) { return A.fonts.measure(s.data(), s.size(), style, px); }
void label(const std::string& s, float x, float y, float h, int st, int px, Color c) { text(s, x, baselineIn(y, h, st, px), st, px, c); }
void labelR(const std::string& s, float right, float y, float h, int st, int px, Color c) { label(s, right - textW(s, st, px), y, h, st, px, c); }
void labelC(const std::string& s, float cx, float y, float h, int st, int px, Color c) { label(s, cx - textW(s, st, px) / 2, y, h, st, px, c); }

std::string fit(const std::string& s, float maxW, int style, int px) {
    if (textW(s, style, px) <= maxW) return s;
    float ell = textW("\xE2\x80\xA6", style, px), w = 0;
    const char* p = s.data();
    const char* e = p + s.size();
    const char* cut = p;
    while (p < e) {
        const char* q = p;
        float a = A.fonts.adv(style, px, u8next(q, e));
        if (w + a + ell > maxW) break;
        w += a; p = q; cut = p;
    }
    return std::string(s.data(), cut) + "\xE2\x80\xA6";
}
std::string fitTail(std::string t, float maxW, int style, int px) {
    if (textW(t, style, px) <= maxW) return t;
    while (!t.empty() && textW("\xE2\x80\xA6" + t, style, px) > maxW) {
        size_t n = 1;
        while (n < t.size() && ((unsigned char)t[n] & 0xC0) == 0x80) ++n;
        t.erase(0, n);
    }
    return "\xE2\x80\xA6" + t;
}

struct UiFamily {  // draw UI in sans, restore reading family after
    int prev;
    UiFamily() { prev = A.fonts.rawFamily(); A.readFam = prev; A.fonts.rawFamily(1); }
    ~UiFamily() { A.fonts.rawFamily(prev); }
};

std::string fmtBytes(long long b) {
    char buf[32];
    if (b >= 1024 * 1024) snprintf(buf, sizeof buf, "%.1f MB", b / 1048576.0);
    else snprintf(buf, sizeof buf, "%lld KB", b / 1024);
    return buf;
}

// ---------------------------------------------------------------- widgets (immediate mode)
bool inR(Rectangle r) { return !A.block && CheckCollisionPointRec(A.mouse, r) && CheckCollisionPointRec(A.mouse, A.clipR); }

bool btnBase(Rectangle r, const std::string& s, bool active, bool outline, int px, bool rep = false) {
    const Theme& t = TH();
    bool h = inR(r);
    if (h) A.hand = true;
    float rad = A.uiPx * 0.45f;
    if (active) rr(r, rad, al(t.accent, 42));
    else if (h) rr(r, rad, al(t.fg, 22));
    if (outline) rrl(r, rad, std::max(1.0f, A.dpi), al(t.dim, 130));
    labelC(s, r.x + r.width / 2, r.y, r.height, active ? ST_BOLD : 0, px ? px : A.uiPx, active ? t.accent : t.fg);
    bool c = h && A.click;
    if (c && rep && !A.clickRepeat) { A.holdOn = true; A.holdR = r; A.holdNext = GetTime() + 0.4; }
    if (c) A.click = false;
    return c;
}
bool btn(Rectangle r, const std::string& s, bool active = false) { return btnBase(r, s, active, false, 0); }
bool btnO(Rectangle r, const std::string& s) { return btnBase(r, s, false, true, 0); }
bool btnOR(Rectangle r, const std::string& s) { return btnBase(r, s, false, true, 0, true); }  // repeats while held

void tri(float cx, float cy, float s, int dir, Color c) {  // dir 0 up, 1 right, 2 down, 3 left
    float p[3][2] = {{0, -s}, {-s, s * 0.7f}, {s, s * 0.7f}};
    for (int k = 0; k < dir; ++k)
        for (auto& v : p) { float x = v[0]; v[0] = -v[1]; v[1] = x; }
    DrawTriangle(Vector2{cx + p[0][0], cy + p[0][1]}, Vector2{cx + p[1][0], cy + p[1][1]}, Vector2{cx + p[2][0], cy + p[2][1]}, c);
}

bool iconBtn(Rectangle r, int dir) {
    bool c = btnBase(r, "", false, true, 0, true);
    tri(r.x + r.width / 2, r.y + r.height / 2, r.height * 0.2f, dir, TH().fg);
    return c;
}

int segmented(Rectangle r, const std::vector<std::string>& labels, int sel) {
    const Theme& t = TH();
    float u = A.uiPx;
    rr(r, u * 0.55f, al(t.fg, 14));
    float w = r.width / labels.size();
    int clicked = -1;
    for (size_t i = 0; i < labels.size(); ++i) {
        Rectangle c{r.x + i * w + u * 0.15f, r.y + u * 0.15f, w - u * 0.3f, r.height - u * 0.3f};
        bool h = inR(c), on = (int)i == sel;
        if (h) A.hand = true;
        if (on) rr(c, u * 0.4f, t.accent);
        else if (h) rr(c, u * 0.4f, al(t.fg, 22));
        labelC(labels[i], c.x + c.width / 2, c.y, c.height, on ? ST_BOLD : 0, A.uiPx, on ? t.bg : t.fg);
        if (h && A.click) { clicked = (int)i; A.click = false; }
    }
    return clicked;
}

bool toggle(Rectangle row, bool on) {
    const Theme& t = TH();
    float u = A.uiPx, w = u * 2.6f, h = u * 1.45f;
    Rectangle sw{row.x + row.width - w, row.y + (row.height - h) / 2, w, h};
    bool hv = inR(row);
    if (hv) A.hand = true;
    rr(sw, h / 2, on ? t.accent : al(t.dim, 110));
    DrawCircleV(Vector2{on ? sw.x + sw.width - h / 2 : sw.x + h / 2, sw.y + h / 2}, h / 2 - u * 0.2f, Color{255, 255, 255, 255});
    bool c = hv && A.click;
    if (c) A.click = false;
    return c;
}

int stepper(float right, float y, float h, const std::string& val, float valW) {
    int r = 0;
    Rectangle plus{right - h, y, h, h}, minus{right - h - valW - h, y, h, h};
    if (btnOR(minus, "-")) r = -1;
    if (btnOR(plus, "+")) r = 1;
    labelC(val, right - h - valW / 2, y, h, 0, A.uiPx, TH().fg);
    return r;
}

int arrowStepper(float right, float y, float h, const std::string& val, float valW) {
    int r = 0;
    Rectangle nx{right - h, y, h, h}, pv{right - h - valW - h, y, h, h};
    if (iconBtn(pv, 3)) r = -1;
    if (iconBtn(nx, 1)) r = 1;
    labelC(val, right - h - valW / 2, y, h, 0, A.uiPx, TH().fg);
    return r;
}

bool slider(int id, float x, float y, float w, float& v) {
    const Theme& t = TH();
    float u = A.uiPx;
    Rectangle hr{x - u * 0.6f, y - u * 0.8f, w + u * 1.2f, u * 1.6f};
    bool h = inR(hr);
    if (h) A.hand = true;
    if (h && A.click) { A.active = id; A.click = false; }
    bool ch = false;
    if (A.active == id && A.mouseDown) {
        float nv = std::clamp((A.mouse.x - x) / w, 0.0f, 1.0f);
        if (nv != v) { v = nv; ch = true; }
    }
    float th = std::max(3.0f, u * 0.3f);
    rr(Rectangle{x, y - th / 2, w, th}, th / 2, al(t.dim, 90));
    rr(Rectangle{x, y - th / 2, std::max(th, w * v), th}, th / 2, t.accent);
    DrawCircleV(Vector2{x + w * v, y}, u * 0.6f, t.accent);
    DrawCircleV(Vector2{x + w * v, y}, u * 0.28f, t.panel);
    return ch;
}

void section(const std::string& s, float x, float y) { label(s, x, y, A.uiPx * 1.5f, ST_BOLD, (int)(A.uiPx * 0.82f), TH().dim); }

Rectangle beginPanel(Panel p, float w, float h) {
    const Theme& t = TH();
    float u = A.uiPx, y0 = barH() + u * 0.35f;
    w = std::min(w, (float)A.W - u * 2);
    h = std::min(h, (float)A.H - y0 - u);
    float x = std::clamp(A.anchor[p] - w / 2, u, std::max(u, A.W - w - u));
    Rectangle r{x, y0, w, h};
    for (int i = 4; i >= 1; --i)
        rr(Rectangle{r.x - i * u * 0.2f, r.y - i * u * 0.1f + u * 0.2f, r.width + i * u * 0.4f, r.height + i * u * 0.4f}, u * 0.8f + i * u * 0.2f, Color{0, 0, 0, 12});
    rr(r, u * 0.8f, t.panel);
    rrl(r, u * 0.8f, std::max(1.0f, A.dpi), al(t.dim, 80));
    A.fonts.flush();
    BeginScissorMode((int)r.x, (int)r.y, (int)r.width, (int)r.height);
    A.pRect = r;
    A.clipR = r;
    return r;
}
void endPanel(const Rectangle& r, float yEnd) {
    A.fonts.flush();
    EndScissorMode();
    A.clipR = Rectangle{0, 0, 1e7f, 1e7f};
    A.pContentH = yEnd - (r.y - A.pScroll) + A.uiPx;
    A.pScroll = std::clamp(A.pScroll, 0.0f, std::max(0.0f, A.pContentH - r.height));
}

// ---------------------------------------------------------------- render: content
void hiRange(const Line& ln, Pos a, Pos b, Color col, float y, float ox) {
    int w0 = (int)ln.w0, w1 = (int)ln.w0 + ln.n - 1;
    if (b.w < w0 || a.w > w1) return;
    auto& L = A.lay;
    for (int i = std::max(a.w, w0); i <= std::min(b.w, w1); ++i) {
        const Word& w = L.words[i];
        int s = i == a.w ? a.c : 0;
        int e = i == b.w ? b.c : (int)w.len;
        if (e <= s && i >= b.w) continue;
        float x0 = w.x + (s > 0 ? prefixW(w, s) : 0);
        float x1 = w.x + (e >= (int)w.len ? wordW(w) : prefixW(w, e));
        if (i < b.w && i < w1) x1 = L.words[i + 1].x;
        if (x1 > x0) fill(ox + x0, y, x1 - x0, ln.h, col);
    }
}

// Draw lines whose doc-y lies in [docTop, docBot) so docTop lands at screenTop; ox = column x.
void drawLines(float docTop, float docBot, float screenTop, float ox) {
    const Theme& t = TH();
    auto& L = A.lay;
    Pos sa = A.selA, sb = A.selB;
    if (sb < sa) std::swap(sa, sb);
    bool haveSel = A.selActive && valid(sa) && valid(sb);
    bool haveMatches = A.panel == P_FIND && !A.matches.empty();
    auto it = std::lower_bound(L.lines.begin(), L.lines.end(), docTop, [](const Line& l, float s) { return l.y + l.h <= s + 0.01f; });
    for (; it != L.lines.end() && it->y < docBot - 0.01f; ++it) {
        const Line& ln = *it;
        float y = ln.y - docTop + screenTop;
        if (ln.kind == 1) {
            if (const Texture2D* tx = imgTexture(L.images[ln.img]))
                DrawTexturePro(*tx, Rectangle{0, 0, (float)tx->width, (float)tx->height},
                               Rectangle{ox + ln.x, y, ln.w, ln.h}, Vector2{0, 0}, 0, WHITE);
        } else if (ln.kind == 2) {
            Color c = t.dim; c.a = 120;
            fill(ox + ln.x, std::floor(y + ln.h / 2), ln.w, std::max(1.0f, A.dpi), c);
        } else {
            if (haveMatches) {
                int w0 = (int)ln.w0, w1 = (int)ln.w0 + ln.n - 1;
                auto m = std::lower_bound(A.matches.begin(), A.matches.end(), w0, [](const Range& r, int w) { return r.b.w < w; });
                for (; m != A.matches.end() && m->a.w <= w1; ++m) {
                    bool cur = (int)(m - A.matches.begin()) == A.curMatch;
                    hiRange(ln, m->a, m->b, cur ? Color{255, 140, 30, 175} : Color{255, 210, 70, 110}, y, ox);
                }
            }
            if (haveSel) hiRange(ln, sa, sb, al(t.accent, 80), y, ox);
            for (uint32_t i = ln.w0; i < ln.w0 + ln.n; ++i) {
                const Word& w = L.words[i];
                float by = ln.base - docTop + screenTop;
                if (w.style & ST_SUP) by -= w.px * 0.45f;       // superscript / subscript: raise or lower the baseline
                else if (w.style & ST_SUB) by += w.px * 0.25f;
                Color tc = w.link >= 0 ? t.accent : t.fg;
                if (w.style & ST_UC) {
                    std::string up = mapCase(L.pool.data() + w.off, w.len, 1);
                    A.fonts.draw(up.data(), up.size(), ox + w.x, by, w.style, w.px, tc, w.fam);
                } else A.fonts.draw(L.pool.data() + w.off, w.len, ox + w.x, by, w.style, w.px, tc, w.fam);
                if (w.style & (ST_UNDER | ST_STRIKE)) {  // text-decoration from the book, joined across the space to the next word
                    float x1 = ox + w.x + wordW(w);
                    if (i + 1 < ln.w0 + ln.n && (L.words[i + 1].style & w.style & (ST_UNDER | ST_STRIKE))) x1 = ox + L.words[i + 1].x;
                    float th = std::max(1.0f, A.dpi);
                    if (w.style & ST_UNDER) fill(ox + w.x, std::floor(by + w.px * 0.14f), x1 - (ox + w.x), th, tc);
                    if (w.style & ST_STRIKE) fill(ox + w.x, std::floor(by - w.px * 0.3f), x1 - (ox + w.x), th, tc);
                }
            }
        }
    }
}

void drawContent() {
    const Theme& t = TH();
    BeginScissorMode(0, 0, A.W, (int)A.viewH);
    auto& L = A.lay;
    bool dual = dualOn() && !A.pageTops.empty();
    if (dual) {
        int n = (int)A.pageTops.size(), p0 = pageIndexOf(A.scroll);
        for (int k = 0; k < 2 && p0 + k < n; ++k) {
            int p = p0 + k;
            float ox = k == 0 ? A.leftX : A.rightX;
            drawLines(A.pageTops[p], p + 1 < n ? A.pageTops[p + 1] : 1e9f, A.dualTop, ox);
            std::string num = std::to_string(p + 1);
            int px = std::max(8, (int)(A.bodyPx * 0.62f));
            float w = A.fonts.measure(num.data(), num.size(), 0, px);
            A.fonts.draw(num.data(), num.size(), ox + A.colW / 2 - w / 2, A.dualTop + A.dualPageH + A.bodyPx * 1.35f, 0, px, al(t.dim, 200));
        }
        fill(std::floor(A.W / 2.0f), A.dualTop, std::max(1.0f, A.dpi), A.dualPageH, al(t.dim, 45));
    } else {
        drawLines(A.scroll, A.scroll + A.viewH, 0, A.left);
    }
    A.fonts.flush();
    EndScissorMode();
    // bookmark ribbons
    float u = A.uiPx;
    for (auto& m : A.marks) {
        if (m.path != A.bookPath || m.chap != A.chap) continue;
        float yd = m.frac * L.height, x, y;
        if (dual) {
            int p = pageIndexOf(yd), p0 = pageIndexOf(A.scroll);
            if (p < p0 || p > p0 + 1) continue;
            y = A.dualTop + yd - A.pageTops[p];
            x = std::min((p == p0 ? A.leftX : A.rightX) + A.colW + u * 0.3f, A.W - u * 1.3f);
        } else {
            y = yd - A.scroll;
            x = std::min(A.left + A.colW + u * 0.8f, A.W - u * 1.3f);
        }
        if (y < 0 || y > A.viewH - u * 2) continue;
        fill(x, y, u * 0.6f, u * 1.4f, t.accent);
        DrawTriangle(Vector2{x, y + u * 1.4f}, Vector2{x + u * 0.3f, y + u * 1.0f}, Vector2{x + u * 0.6f, y + u * 1.4f}, t.bg);
    }
}

void drawFooter() {
    const Theme& t = TH();
    float y0 = A.viewH;
    fill(0, y0, A.W, A.footerH, t.bg);
    float th = std::max(2.0f, std::floor(A.dpi * 2));
    fill(0, y0, A.W, th, al(t.dim, 50));
    fill(0, y0, A.W * progress(), th, t.accent);
    int px = (int)(A.uiPx * 0.9f);
    float base = baselineIn(y0 + th, A.footerH - th, 0, px);
    float pad = A.uiPx * 1.2f;
    char right[96];
    char pg[24];
    if (dualOn() && curPage() < pageCount()) snprintf(pg, sizeof pg, "%d-%d", curPage(), curPage() + 1);
    else snprintf(pg, sizeof pg, "%d", curPage());
    pages::Where w = bookWhere();
    snprintf(right, sizeof right, "%d / %d  \xC2\xB7  ch %d / %d  \xC2\xB7  %d%%", w.page, w.totalPages, w.chapter, w.totalChapters, (int)(progress() * 100));
    float rw = textW(right, 0, px);
    text(right, A.W - pad - rw, base, 0, px, t.dim);
    text(fit(chapterTitle(), A.W - rw - pad * 3, 0, px), pad, base, 0, px, t.dim);
}

void drawChip() {
    if (!A.selActive || A.selecting || A.chipScroll != A.scroll || A.panel == P_TOC) return;
    const Theme& t = TH();
    float u = A.uiPx;
    float w = textW("Copy", 0, A.uiPx) + u * 2.2f, h = u * 2.1f;
    Rectangle r{std::clamp(A.chipPos.x - w / 2, u, std::max(u, A.W - w - u)), std::max(u * 0.6f, A.chipPos.y - h - u * 0.9f), w, h};
    A.chipR = r;
    bool hv = inR(r);
    if (hv) A.hand = true;
    rr(Rectangle{r.x, r.y + u * 0.15f, r.width, r.height}, u * 0.5f, Color{0, 0, 0, 40});
    rr(r, u * 0.5f, hv ? t.accent : t.fg);
    labelC("Copy", r.x + r.width / 2, r.y, r.height, 0, A.uiPx, t.bg);
}

void drawToast() {
    double now = GetTime();
    if (A.toastUntil <= now) return;
    const Theme& t = TH();
    float u = A.uiPx;
    float k = (float)std::clamp((A.toastUntil - now) / 0.3, 0.0, 1.0);
    std::string s = fit(A.toastMsg, A.W - u * 6, 0, A.uiPx);
    float w = textW(s, 0, A.uiPx) + u * 2.6f, h = u * 2.4f;
    Rectangle r{(A.W - w) / 2, A.viewH - h - u * 1.4f, w, h};
    rr(r, h / 2, al(t.fg, (int)(235 * k)));
    labelC(s, r.x + r.width / 2, r.y, r.height, 0, A.uiPx, al(t.bg, (int)(255 * k)));
}

// ---------------------------------------------------------------- render: top bar
void drawGear(float cx, float cy, float r, Color c, Color hole) {
    for (int i = 0; i < 4; ++i) DrawRectanglePro(Rectangle{cx, cy, r * 0.5f, r * 2.0f}, Vector2{r * 0.25f, r}, i * 45.0f, c);
    DrawCircleV(Vector2{cx, cy}, r * 0.78f, c);
    DrawCircleV(Vector2{cx, cy}, r * 0.34f, hole);
}

void drawBar() {
    if (A.barT < 0.01f) return;
    const Theme& t = TH();
    float u = A.uiPx, bh = barH();
    float e = A.barT * A.barT * (3 - 2 * A.barT), oy = -(1 - e) * bh;
    DrawRectangleGradientV(0, (int)(bh + oy), A.W, (int)(u * 0.8f), Color{0, 0, 0, (unsigned char)(34 * e)}, Color{0, 0, 0, 0});
    fill(0, oy, A.W, bh, al(t.panel, 250));
    fill(0, oy + bh - std::max(1.0f, A.dpi), A.W, std::max(1.0f, A.dpi), al(t.dim, 60));
    float bhB = u * 2.0f, by = oy + (bh - bhB) / 2, gap = u * 0.15f, padX = u * 0.9f;
    struct It { const char* s; Panel p; };
    std::vector<It> Ls, Rs;
    if (A.book) {
        Ls = {{"Library", P_LIB}, {"Contents", P_TOC}, {"Go to", P_GOTO}, {"Find", P_FIND}};
        Rs = {{"View", P_VIEW}, {"Text", P_TEXT}, {"Info", P_INFO}, {"", P_SET}, {"?", P_HELP}};
    } else {
        Ls = {{"Library", P_LIB}};
        Rs = {{"View", P_VIEW}, {"Text", P_TEXT}, {"", P_SET}, {"?", P_HELP}};
    }
    float x = u * 0.8f;
    for (auto& it : Ls) {
        float w = textW(it.s, 0, A.uiPx) + padX * 2;
        A.anchor[it.p] = x + w / 2;
        if (btn(Rectangle{x, by, w, bhB}, it.s, A.panel == it.p)) togglePanel(it.p);
        x += w + gap;
    }
    float leftEnd = x, xr = A.W - u * 0.8f;
    for (size_t i = Rs.size(); i-- > 0;) {
        auto& it = Rs[i];
        bool sq = it.p == P_HELP || it.p == P_SET;
        float w = sq ? bhB : textW(it.s, 0, A.uiPx) + padX * 2;
        xr -= w;
        A.anchor[it.p] = xr + w / 2;
        if (btn(Rectangle{xr, by, w, bhB}, it.s, A.panel == it.p)) togglePanel(it.p);
        if (it.p == P_SET) drawGear(xr + w / 2, by + bhB / 2, u * 0.62f, A.panel == it.p ? t.accent : t.fg, A.panel == it.p ? al(t.panel, 255) : t.panel);
        xr -= gap;
    }
    A.anchor[P_HELP] = A.W / 2.0f;
    if (A.book) {
        float av = xr - leftEnd - u * 3;
        if (av > u * 8) labelC(fit(A.book->title, av, 0, A.uiPx), (leftEnd + xr) / 2, by, bhB, 0, A.uiPx, al(t.dim, 230));
    }
}

// ---------------------------------------------------------------- render: panels
void drawToc() {
    const Theme& t = TH();
    float u = A.uiPx, top = barH(), pw = (float)tocPanelW();
    fill(0, top, A.W, A.H - top, Color{0, 0, 0, 90});
    fill(0, top, pw, A.H - top, t.panel);
    float rowH = tocRow(), headH = tocHead(), pad = u * 1.2f;
    A.fonts.flush();
    label(fit(A.book->title, pw - pad * 2, ST_BOLD, A.uiPx), pad, top, headH, ST_BOLD, A.uiPx, t.fg);
    fill(pad, top + headH - 1, pw - pad * 2, std::max(1.0f, A.dpi), al(t.dim, 70));
    A.fonts.flush();
    BeginScissorMode(0, (int)(top + headH), (int)pw, (int)(A.H - top - headH));
    int cur = currentTocIndex();
    auto& toc = A.book->toc;
    for (size_t i = 0; i < toc.size(); ++i) {
        float y = top + headH + i * rowH - A.tocScroll;
        if (y + rowH < top + headH || y > A.H) continue;
        if ((int)i == A.tocSel) fill(0, y, pw, rowH, al(t.accent, 38));
        if ((int)i == cur) fill(0, y + rowH * 0.2f, std::max(3.0f, 3 * A.dpi), rowH * 0.6f, t.accent);
        float ind = pad + toc[i].level * u * 1.2f;
        int st = (int)i == cur ? ST_BOLD : 0;
        label(fit(toc[i].label, pw - ind - pad, st, A.uiPx), ind, y, rowH, st, A.uiPx, t.fg);
    }
    A.fonts.flush();
    EndScissorMode();
}

void panelView() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.1f, gap = u * 0.6f, cardH = u * 4.6f, row = u * 2.4f;
    int nth = (int)THEMES.size(), vis = std::min(3, nth);
    float h = pad + u * 1.7f + cardH + u * 0.8f + u * 1.7f + row + u * 0.8f + u * 1.7f + row + u * 0.8f + u * 1.7f + row + u * 0.2f + u * 1.3f + pad;
    h += u * 0.8f + u * 1.7f + row * 2;  // the BEHAVIOUR section: top bar, smooth scrolling
    Rectangle r = beginPanel(P_VIEW, u * 25, h);
    float x = r.x + pad, iw = r.width - pad * 2, y = r.y + pad - A.pScroll;
    section("THEME", x, y);
    y += u * 1.7f;
    {  // sideways strip: arrows at both ends, three themes at a time
        int maxFirst = std::max(0, nth - vis);
        if (A.themeSeen != A.theme) { A.themeSeen = A.theme; A.themeFirst = std::clamp(A.theme - vis / 2, 0, maxFirst); }  // keep the chosen one in view
        A.themeFirst = std::clamp(A.themeFirst, 0, maxFirst);
        char cnt[24];
        snprintf(cnt, sizeof cnt, "%d / %d", A.theme + 1, nth);
        labelR(cnt, x + iw, y - u * 1.7f, u * 1.5f, 0, (int)(u * 0.82f), t.dim);
        float aw = u * 2.2f;
        Rectangle la{x, y, aw, cardH}, ra{x + iw - aw, y, aw, cardH};
        bool canL = A.themeFirst > 0, canR = A.themeFirst < maxFirst;
        auto arrow = [&](Rectangle ar, int dir, bool can) {
            if (can) return iconBtn(ar, dir);
            tri(ar.x + ar.width / 2, ar.y + ar.height / 2, ar.height * 0.12f, dir, al(t.dim, 90));  // at the end: dimmed, inert
            return false;
        };
        if (arrow(la, 3, canL)) A.themeFirst = std::max(0, A.themeFirst - 1);
        if (arrow(ra, 1, canR)) A.themeFirst = std::min(maxFirst, A.themeFirst + 1);
        float sx = x + aw + gap, sw = iw - (aw + gap) * 2, cw = (sw - gap * (vis - 1)) / vis;
        for (int k = 0; k < vis; ++k) {
            int i = A.themeFirst + k;
            Rectangle c{sx + k * (cw + gap), y, cw, cardH};
            const Theme& ti = THEMES[i];
            bool on = i == A.theme, hv = inR(c);
            if (hv) A.hand = true;
            rr(c, u * 0.6f, ti.bg);
            rrl(c, u * 0.6f, on ? std::max(2.0f, A.dpi * 2) : std::max(1.0f, A.dpi), on ? t.accent : al(t.dim, 130));
            labelC("Aa", c.x + c.width / 2, c.y + u * 0.3f, u * 2.2f, ST_BOLD, (int)(u * 1.5f), ti.fg);
            fill(c.x + c.width / 2 - u * 0.9f, c.y + u * 2.55f, u * 1.8f, std::max(2.0f, A.dpi * 2), ti.accent);
            labelC(fit(ti.name, c.width - u * 0.4f, 0, (int)(u * 0.78f)), c.x + c.width / 2, c.y + u * 2.7f, u * 1.7f, 0, (int)(u * 0.78f), ti.dim);
            if (hv && A.click) { A.click = false; A.theme = i; A.themeSeen = i; A.dirty = true; markSave(); }
        }
    }
    y += cardH + u * 0.8f;
    section("FONT", x, y);
    y += u * 1.7f;
    bool sans = A.readFam == 1;
    int k = segmented(Rectangle{x, y, iw, row}, {"Serif", "Sans"}, sans ? 1 : 0);
    if (k >= 0 && (k == 1) != sans && (k == 0 || A.fonts.hasSans()))
        defer([] { if (A.fonts.toggleFamily()) { relayout(-1); saveState(); } });
    y += row + u * 0.8f;
    section("TEXT SIZE", x, y);
    y += u * 1.7f;
    label("Size", x, y, row, 0, A.uiPx, t.fg);
    int s = stepper(x + iw, y, row, std::to_string(A.fontPt) + " pt", u * 4.5f);
    if (s) { int pt = A.fontPt + s; defer([pt] { changeSize(pt); }); }
    y += row + u * 0.8f;
    section("PAGE LAYOUT", x, y);
    y += u * 1.7f;
    int lk = segmented(Rectangle{x, y, iw, row}, {"Single", "Dual", "Auto"}, A.dualMode);
    if (lk >= 0 && lk != A.dualMode) defer([lk] { A.dualMode = lk; relayout(-1); saveState(); });
    y += row + u * 0.2f;
    bool wantDual = A.dualMode == 1 || (A.dualMode == 2 && A.full);
    std::string hint = A.dualMode == 2 ? "Auto: two pages in fullscreen (F11)"
                     : wantDual && !dualOn() ? "Window too narrow for two pages"
                     : A.dualMode == 1 ? "Two pages side by side" : "One scrolling page";
    label(hint, x, y, u * 1.3f, 0, (int)(u * 0.8f), t.dim);
    y += u * 1.3f + u * 0.8f;
    section("BEHAVIOUR", x, y);
    y += u * 1.7f;
    label("Always show top bar", x, y, row, 0, A.uiPx, t.fg);
    if (toggle(Rectangle{x, y, iw, row}, A.pinBar)) { A.pinBar = !A.pinBar; markSave(); A.dirty = true; }
    y += row;
    label("Smooth scrolling", x, y, row, 0, A.uiPx, t.fg);
    if (toggle(Rectangle{x, y, iw, row}, A.smooth)) { A.smooth = !A.smooth; markSave(); A.dirty = true; }
    y += row;
    endPanel(r, y);
}

void panelText() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.1f, row = u * 2.6f, rh = u * 2.0f, secH = u * 1.7f, gapS = u * 0.8f, hintH = u * 1.4f;
    bool custom = A.lineMode == 1;
    float h = pad + secH + row * (3 + (custom ? 1 : 0)) + hintH + gapS + secH + row * 4 + hintH + gapS + u * 2.4f + pad;
    Rectangle r = beginPanel(P_TEXT, u * 26, h);
    float x = r.x + pad, iw = r.width - pad * 2, y = r.y + pad - A.pScroll;
    auto seg = [&](float w, const std::vector<std::string>& labels, int sel) {
        return segmented(Rectangle{x + iw - w, y + (row - rh) / 2, w, rh}, labels, sel);
    };

    // ---- layout: what the reader decides. "Book" means the book's own CSS decides (the default).
    section("LAYOUT", x, y);
    y += secH;
    label("Column width", x, y, row, 0, A.uiPx, t.fg);
    int k = seg(u * 14.0f, {"Narrow", "Medium", "Wide"}, A.colIdx);
    if (k >= 0 && k != A.colIdx) defer([k] { A.colIdx = k; relayout(-1); saveState(); });
    y += row;

    label("Line spacing", x, y, row, 0, A.uiPx, t.fg);
    k = seg(u * 10.0f, {"Book", "Custom"}, A.lineMode);
    if (k >= 0 && k != A.lineMode) defer([k] { A.lineMode = k; relayout(-1); saveState(); });
    y += row;
    if (custom) {
        label("Spacing", x + u * 1.2f, y, row, 0, A.uiPx, t.dim);
        char sp[16];
        snprintf(sp, sizeof sp, "%.1f", A.spacing);
        int st = stepper(x + iw, y + (row - rh) / 2, rh, sp, u * 3.2f);
        if (st) {
            float ns = std::clamp((float)std::lround((A.spacing + st * 0.1f) * 10) / 10.0f, 1.2f, 2.2f);
            defer([ns] { A.spacing = ns; relayout(-1); saveState(); });
        }
        y += row;
    }

    label("Alignment", x, y, row, 0, A.uiPx, t.fg);
    k = seg(u * 15.5f, {"Book", "Justify", "Left"}, A.alignMode);
    if (k >= 0 && k != A.alignMode) defer([k] { A.alignMode = k; relayout(-1); saveState(); });
    y += row;
    label("Book follows the book's own line height and alignment", x, y, hintH, 0, (int)(u * 0.8f), t.dim);
    y += hintH + gapS;

    // ---- the book's own styling
    section("BOOK STYLING", x, y);
    y += secH;
    bool fmt = A.bookCss, fnt = A.bookCss && A.bookFonts;
    label("Use the book's formatting", x, y, row, 0, A.uiPx, t.fg);
    if (toggle(Rectangle{x, y, iw, row}, A.bookCss)) defer([] {
        A.bookCss = !A.bookCss;
        if (A.book) openChapter(A.chap, A.lay.height > 0 ? A.scroll / A.lay.height : 0.0f);
        saveState();
    });
    y += row;

    label("Use the book's fonts", x, y, row, 0, A.uiPx, fmt ? t.fg : t.dim);
    if (toggle(Rectangle{x, y, iw, row}, A.bookFonts) && fmt) defer([] { A.bookFonts = !A.bookFonts; refontBook(); });
    y += row;

    label("If the book's font is missing, try:", x + u * 1.2f, y, hintH, 0, (int)(u * 0.8f), fnt ? t.dim : al(t.dim, 130));
    y += hintH;
    label("Installed fonts", x + u * 1.2f, y, row, 0, A.uiPx, fnt ? t.fg : t.dim);
    if (toggle(Rectangle{x, y, iw, row}, A.sysFonts) && fnt) defer([] { A.sysFonts = !A.sysFonts; refontBook(); });
    y += row;
    label("epubr fonts folder", x + u * 1.2f, y, row, 0, A.uiPx, fnt ? t.fg : t.dim);
    if (toggle(Rectangle{x, y, iw, row}, A.packFonts) && fnt) defer([] { A.packFonts = !A.packFonts; refontBook(); });
    y += row + gapS;

    if (btnO(Rectangle{x, y, iw, u * 2.4f}, "Reset to book defaults"))
        defer([] { A.spacing = 1.5f; A.lineMode = 0; A.alignMode = 0; A.colIdx = 1; A.bookCss = true; A.bookFonts = true; A.sysFonts = true; A.packFonts = true; A.fonts.clearBookFonts(); if (A.book) openChapter(A.chap, A.lay.height > 0 ? A.scroll / A.lay.height : 0.0f); else relayout(-1); saveState(); });
    endPanel(r, y + u * 2.4f);
}

void panelGoto() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.1f, rowH = u * 2.2f, slH = u * 1.8f, blk = rowH + slH + u * 0.5f;
    float h = pad + u * 1.9f + blk * 3 + pad - u * 0.5f;
    Rectangle r = beginPanel(P_GOTO, u * 26, h);
    float x = r.x + pad, iw = r.width - pad * 2, y = r.y + pad - A.pScroll;
    int nCh = (int)A.book->spine.size();
    label(fit("Now: " + chapterTitle(), iw, 0, A.uiPx), x, y, u * 1.5f, 0, (int)(u * 0.88f), t.dim);
    y += u * 1.9f;

    // chapter
    label("Chapter", x, y, rowH, ST_BOLD, A.uiPx, t.fg);
    int d = arrowStepper(x + iw, y, rowH, std::to_string(A.chap + 1) + " / " + std::to_string(nCh), u * 5.0f);
    if (d) { int nc = A.chap + d; defer([nc] { gotoChapter(nc); }); }
    y += rowH + slH / 2;
    float v = nCh > 1 ? (float)A.chap / (nCh - 1) : 0;
    if (nCh > 1 && slider(1, x + u * 0.6f, y, iw - u * 1.2f, v)) {
        int nc = (int)std::lround(v * (nCh - 1));
        if (nc != A.chap) defer([nc] { gotoChapter(nc); });
    }
    y += slH / 2 + u * 0.5f;

    // page in chapter
    int np = pageCount(), cp = curPage();
    label("Page in chapter", x, y, rowH, ST_BOLD, A.uiPx, t.fg);
    d = arrowStepper(x + iw, y, rowH, std::to_string(cp) + " / " + std::to_string(np), u * 5.0f);
    if (d) { int p = cp + d; defer([p] { goPage(p); }); }
    y += rowH + slH / 2;
    v = np > 1 ? (float)(cp - 1) / (np - 1) : 0;
    if (np > 1 && slider(2, x + u * 0.6f, y, iw - u * 1.2f, v)) {
        int p = 1 + (int)std::lround(v * (np - 1));
        if (p != cp) defer([p] { goPage(p); });
    }
    y += slH / 2 + u * 0.5f;

    // whole book
    char pc[48];
    {
        pages::Where w = bookWhere();
        snprintf(pc, sizeof pc, "%d / %d  \xC2\xB7  %d%%", w.page, w.totalPages, (int)(progress() * 100));
    }
    label("Book", x, y, rowH, ST_BOLD, A.uiPx, t.fg);
    labelR(pc, x + iw, y, rowH, 0, A.uiPx, t.fg);
    y += rowH + slH / 2;
    v = progress();
    if (slider(3, x + u * 0.6f, y, iw - u * 1.2f, v)) { float f = v; defer([f] { seekBook(f); }); }
    endPanel(r, y + slH / 2);
}

// ---------------------------------------------------------------- text editing
// Every text box (Home search, the Organize fields, the Settings folder and the Find box) edits through textedit.h:
// caret and selection with keys and mouse, word moves, copy / cut / paste, undo, double and triple click, and a
// right-click menu. id 1..6 are the fields focusFields() knows, 7 is the Find box.
std::string* fieldStr(int id) {
    switch (id) { case 1: return &A.hsQuery; case 2: return &A.edCat; case 3: return &A.edTags; case 4: return &A.edSeries; case 5: return &A.edNo; case 6: return &A.setPath; case 7: return &A.findQ; }
    return nullptr;
}
App::Editor& edOf(int id) { return id == 7 ? A.findEd : A.fieldEd; }
size_t fieldMax(int id) { return id == 7 ? 200 : 160; }
bool shiftDown() { return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); }

// Brings an editor in line with its text: another field, or text changed by something else (a chip, Esc, a reset),
// puts the caret at the end.
void edSync(int id, const std::string& s) {
    App::Editor& e = edOf(id);
    if (e.id != id) { e = App::Editor(); e.id = id; e.st.caret = e.st.anchor = (int)s.size(); e.snap = s; return; }
    if (s != e.snap) { e.st.caret = e.st.anchor = (int)s.size(); e.snap = s; }
    textedit::clamp(e.st, s);
}

enum EdAct { ED_UNDO = 1, ED_REDO, ED_CUT, ED_COPY, ED_PASTE, ED_ALL };

void edDone(int id, std::string& s, bool changed) {
    App::Editor& e = edOf(id);
    e.snap = s;
    e.act = GetTime();
    A.dirty = true;
    if (changed && id == 7) runFind(true);
}

void editAction(int id, int act) {
    std::string* s = fieldStr(id);
    if (!s) return;
    edSync(id, *s);
    textedit::State& st = edOf(id).st;
    bool changed = false;
    switch (act) {
        case ED_UNDO: changed = textedit::undo(st, *s); break;
        case ED_REDO: changed = textedit::redo(st, *s); break;
        case ED_COPY: if (st.hasSel()) SetClipboardText(textedit::selected(st, *s).c_str()); break;
        case ED_CUT: { std::string out; if (textedit::cut(st, *s, out)) { SetClipboardText(out.c_str()); changed = true; } break; }
        case ED_PASTE: {
            const char* cb = GetClipboardText();
            if (cb && *cb) changed = textedit::insert(st, *s, textedit::sanitize(cb, id == 5), fieldMax(id));
            break;
        }
        case ED_ALL: textedit::selectAll(st, *s); break;
    }
    edDone(id, *s, changed);
}

// One key press while a text box has the focus. True if it was an editing key.
bool editorKey(int id, int c, bool ctrl, bool shift) {
    std::string* s = fieldStr(id);
    if (!s) return false;
    edSync(id, *s);
    textedit::State& st = edOf(id).st;
    using textedit::Move;
    bool changed = false, handled = true;
    switch (c) {
        case KEY_LEFT: textedit::move(st, *s, ctrl ? Move::WordLeft : Move::Left, shift); break;
        case KEY_RIGHT: textedit::move(st, *s, ctrl ? Move::WordRight : Move::Right, shift); break;
        case KEY_HOME: textedit::move(st, *s, Move::Home, shift); break;
        case KEY_END: textedit::move(st, *s, Move::End, shift); break;
        case KEY_BACKSPACE: changed = textedit::backspace(st, *s, ctrl); break;
        case KEY_DELETE:
            if (shift && !ctrl) { editAction(id, ED_CUT); return true; }   // Shift+Delete cuts, as in other programs
            changed = textedit::del(st, *s, ctrl);
            break;
        case KEY_INSERT:
            if (ctrl) { editAction(id, ED_COPY); return true; }
            if (shift) { editAction(id, ED_PASTE); return true; }
            handled = false;
            break;
        case KEY_A: if (ctrl) textedit::selectAll(st, *s); else handled = false; break;
        case KEY_C: if (ctrl) { editAction(id, ED_COPY); return true; } handled = false; break;
        case KEY_X: if (ctrl) { editAction(id, ED_CUT); return true; } handled = false; break;
        case KEY_V: if (ctrl) { editAction(id, ED_PASTE); return true; } handled = false; break;
        case KEY_Z: if (ctrl) { editAction(id, shift ? ED_REDO : ED_UNDO); return true; } handled = false; break;
        case KEY_Y: if (ctrl) { editAction(id, ED_REDO); return true; } handled = false; break;
        default: handled = false; break;
    }
    if (handled) edDone(id, *s, changed);
    return handled;
}

// A typed character. True if the text changed.
bool edInsertChar(int id, int ch) {
    std::string* s = fieldStr(id);
    if (!s || ch < 32 || ch == 127 || (ch >= 0x80 && ch < 0xA0)) return false;
    if (id == 5 && !((ch >= '0' && ch <= '9') || ch == '.')) return false;
    edSync(id, *s);
    std::string add;
    putUtf8(add, (uint32_t)ch);
    bool changed = textedit::insert(edOf(id).st, *s, add, fieldMax(id));
    edDone(id, *s, false);   // the Find box is searched once per frame, after all typed characters
    return changed;
}

void openFieldMenu(int id) {
    const char* cb = GetClipboardText();   // asked once, when the menu opens
    A.ctxPaste = cb && *cb;
    A.ctxOn = true; A.ctxKind = 1; A.ctxField = id; A.ctxPos = A.mouse; A.dirty = true;
}

// A mouse press (kind 1), or right-press (kind 2), on a text box. tx is where its text starts. mapClick: the box shows its whole
// text, so the click position means something (a long text of a box that is not focused shows only its end).
void edPointer(int id, std::string& s, const std::vector<int>& b, const std::vector<float>& xs, float tx, int kind, bool mapClick) {
    App::Editor& e = edOf(id);
    textedit::State& st = e.st;
    float rel = A.mouse.x - tx + st.scrollX;
    double now = GetTime();
    A.focusSet = true;
    A.dirty = true;
    e.act = now;
    if (kind == 2) {   // right-click: keep a selection that was clicked on, otherwise put the caret there
        int idx = mapClick ? textedit::nearest(b, xs, rel) : (int)s.size();
        if (!(st.hasSel() && idx >= st.lo() && idx <= st.hi())) textedit::setCaret(st, s, idx, false);
        if (id <= 6) A.focus = id;
        openFieldMenu(id);
        return;
    }
    bool again = A.fClickId == id && now - A.fClickT < 0.45 && std::fabs(A.mouse.x - A.fClickX) < 5;
    A.fClickN = again ? A.fClickN % 3 + 1 : 1;
    A.fClickId = id; A.fClickT = now; A.fClickX = A.mouse.x;
    if (A.fClickN == 1) textedit::setCaret(st, s, mapClick ? textedit::nearest(b, xs, rel) : (int)s.size(), shiftDown());
    else if (A.fClickN == 2) {
        int a, c;
        textedit::wordBounds(s, textedit::charAt(b, xs, rel), a, c);
        st.anchor = a; st.caret = c;
    } else textedit::selectAll(st, s);
    A.fDrag = id;
}

// Draws the selection, text and caret of the box with the focus and handles the mouse in it. hit is the whole box,
// the text lives in [tx, tx + tw]; cpad is how much of the box height stays free above and below the caret.
void editField(int id, std::string& s, Rectangle hit, float tx, float tw, float cpad = 0.25f) {
    const Theme& t = TH();
    edSync(id, s);
    App::Editor& e = edOf(id);
    textedit::State& st = e.st;
    std::vector<int> b;
    std::vector<float> xs;
    textedit::layout(s, [](uint32_t cp) { return A.fonts.adv(0, A.uiPx, cp); }, b, xs);
    bool hv = inR(hit);
    if (hv) A.hand = true;
    if (hv && A.rclick) { A.rclick = false; edPointer(id, s, b, xs, tx, 2, true); }
    else if (hv && A.click) { A.click = false; edPointer(id, s, b, xs, tx, 1, true); }
    else if (A.fDrag == id) {
        if (!A.mouseDown) A.fDrag = 0;
        else {   // dragging: the caret follows the mouse; past an end of the box the text scrolls along
            float mx = std::clamp(A.mouse.x, tx - 4, tx + tw + 4);
            int idx = textedit::nearest(b, xs, mx - tx + st.scrollX);
            if (idx != st.caret) { st.caret = idx; e.act = GetTime(); }
            A.dirty = true;
        }
    }
    textedit::clamp(st, s);
    float total = xs.back(), cx = textedit::xOf(b, xs, st.caret);   // keep the caret in view
    if (cx - st.scrollX > tw - 1) st.scrollX = cx - (tw - 1);
    if (cx < st.scrollX) st.scrollX = cx;
    st.scrollX = std::clamp(st.scrollX, 0.0f, std::max(0.0f, total - tw + 2));
    float h = hit.height;
    if (st.hasSel()) {
        float a = std::max(0.0f, textedit::xOf(b, xs, st.lo()) - st.scrollX), c = std::min(tw, textedit::xOf(b, xs, st.hi()) - st.scrollX);
        if (c > a) fill(tx + a, hit.y + h * 0.2f, c - a, h * 0.6f, al(t.accent, 90));
    }
    size_t k0 = std::lower_bound(xs.begin(), xs.end(), st.scrollX - 0.01f) - xs.begin();
    size_t k1 = std::upper_bound(xs.begin(), xs.end(), st.scrollX + tw + 0.01f) - xs.begin();
    if (k1 > 0) --k1;
    if (k1 > k0) label(s.substr(b[k0], b[k1] - b[k0]), tx + xs[k0] - st.scrollX, hit.y, h, 0, A.uiPx, t.fg);
    double now = GetTime();
    if (!st.hasSel() && (now - e.act < 0.5 || ((int)(now * 2)) % 2 == 0))
        fill(tx + cx - st.scrollX, hit.y + h * cpad, std::max(1.0f, A.dpi), h * (1 - 2 * cpad), t.fg);
}

// ---------------------------------------------------------------- right-click menu and online search
void ctxClose() { A.ctxOn = false; A.dirty = true; }

// The selected text made fit for a web search: one line, no punctuation around it, not absurdly long.
std::string searchTerm(const std::string& in) {
    std::string t, w = textedit::sanitize(in, false);
    bool sp = true;
    for (char c : w) {
        if (c == ' ') { if (!sp) t += ' '; sp = true; }
        else { t += c; sp = false; }
    }
    auto edge = [&](bool front) -> bool {   // drop one punctuation mark, quote or dash from an end
        if (t.empty()) return false;
        if (front) {
            unsigned char c = (unsigned char)t[0];
            if (c < 0x80 && (std::ispunct(c) || c == ' ')) { t.erase(0, 1); return true; }
            if (t.size() >= 3 && c == 0xE2 && (unsigned char)t[1] == 0x80) { t.erase(0, 3); return true; }
            if (t.size() >= 2 && c == 0xC2 && ((unsigned char)t[1] == 0xAB || (unsigned char)t[1] == 0xBB)) { t.erase(0, 2); return true; }
        } else {
            unsigned char c = (unsigned char)t.back();
            if (c < 0x80 && (std::ispunct(c) || c == ' ')) { t.pop_back(); return true; }
            size_t n = t.size();
            if (n >= 3 && (unsigned char)t[n - 3] == 0xE2 && (unsigned char)t[n - 2] == 0x80) { t.erase(n - 3); return true; }
            if (n >= 2 && (unsigned char)t[n - 2] == 0xC2 && ((unsigned char)t[n - 1] == 0xAB || (unsigned char)t[n - 1] == 0xBB)) { t.erase(n - 2); return true; }
        }
        return false;
    };
    while (edge(true)) {}
    while (edge(false)) {}
    if (t.size() > 120) {
        size_t n = 120;
        while (n > 0 && ((unsigned char)t[n] & 0xC0) == 0x80) --n;
        t.resize(n);
    }
    return t;
}

bool hasLetters(const std::string& t) {
    for (unsigned char c : t) if (c >= 0x80 || std::isalnum(c)) return true;
    return false;
}

std::string urlEncode(const std::string& q) {
    static const char* HEX = "0123456789ABCDEF";
    std::string o;
    for (unsigned char c : q) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~') o += (char)c;
        else if (c == ' ') o += '+';
        else { o += '%'; o += HEX[c >> 4]; o += HEX[c & 15]; }
    }
    return o;
}

// A word or a short phrase is looked up as a definition ("define serendipity"); a longer selection is searched as it is.
std::string searchQuery(const std::string& term) {
    int words = 1;
    for (char c : term) if (c == ' ') ++words;
    return words <= 4 ? "define " + term : term;
}

void searchOnline(const std::string& selection) {
    std::string term = searchTerm(selection);
    if (!hasLetters(term)) { toast("Select a word to search for"); return; }
    std::string url = "https://www.ecosia.org/search?q=" + urlEncode(searchQuery(term)), err;
    if (!openUrl(url, err)) toast(err.empty() ? "Could not open the browser" : err);
}

void searchSelection() {
    if (!A.selActive) { toast("Select a word first (double-click), then press Ctrl+D"); return; }
    searchOnline(selectedText());
}

// Right-click on the book's text: a click on the selection keeps it, a click on a word selects that word.
void openReaderMenu(Vector2 m) {
    if (!A.book || A.lay.words.empty()) return;
    Pos p = hitPos(m, 0);
    bool inside = false;
    if (A.selActive && valid(p)) {
        Pos a = A.selA, b = A.selB;
        if (b < a) std::swap(a, b);
        inside = !(p < a) && !(b < p);
    }
    if (!inside) {
        if (!valid(p) || p.w >= (int)A.lay.words.size()) return;   // empty space: no menu
        Pos a, b;
        wordAt(p, a, b);
        A.selA = a; A.selB = b; A.selActive = true; A.selecting = false;
    }
    A.chipScroll = -1;   // no floating Copy button next to the menu
    A.ctxTerm = selectedText();
    A.ctxOn = true; A.ctxKind = 2; A.ctxPos = m; A.dirty = true;
}

void drawCtxMenu() {
    if (!A.ctxOn) return;
    const Theme& t = TH();
    float u = A.uiPx;
    struct Item { std::string s, hint; int id; bool on; };
    std::vector<Item> items;
    if (A.ctxKind == 1) {
        std::string* s = fieldStr(A.ctxField);
        if (!s) { ctxClose(); return; }
        textedit::State& st = edOf(A.ctxField).st;
        bool sel = st.hasSel();
        items = {{"Undo", "Ctrl+Z", ED_UNDO, !st.undo.empty()}, {"Cut", "Ctrl+X", ED_CUT, sel}, {"Copy", "Ctrl+C", ED_COPY, sel},
                 {"Paste", "Ctrl+V", ED_PASTE, A.ctxPaste}, {"Select all", "Ctrl+A", ED_ALL, !s->empty()}};
    } else {
        std::string term = searchTerm(A.ctxTerm);
        items = {{"Copy", "Ctrl+C", 20, true}, {"Search online", hasLetters(term) ? "define \xE2\x80\x9C" + term + "\xE2\x80\x9D" : "", 21, hasLetters(term)}, {"Select all", "Ctrl+A", 22, true}};
        if (term.empty() || !hasLetters(term)) items[1].hint = "";
    }
    float w = u * (A.ctxKind == 2 ? 23 : 16), rowH = u * 2.4f, pad = u * 0.5f, h = items.size() * rowH + pad * 2;
    float x = std::clamp(A.ctxPos.x, u, std::max(u, A.W - w - u)), y = std::clamp(A.ctxPos.y, u, std::max(u, A.H - h - u));
    Rectangle r{x, y, w, h};
    for (int i = 4; i >= 1; --i)
        rr(Rectangle{r.x - i * u * 0.2f, r.y - i * u * 0.1f + u * 0.2f, r.width + i * u * 0.4f, r.height + i * u * 0.4f}, u * 0.8f + i * u * 0.2f, Color{0, 0, 0, 12});
    rr(r, u * 0.8f, t.panel);
    rrl(r, u * 0.8f, std::max(1.0f, A.dpi), al(t.dim, 90));
    int pick = 0;
    for (size_t i = 0; i < items.size(); ++i) {
        Rectangle ir{r.x + pad, r.y + pad + i * rowH, r.width - pad * 2, rowH};
        bool hv = items[i].on && inR(ir);
        if (hv) { A.hand = true; rr(ir, u * 0.5f, al(t.fg, 20)); }
        label(items[i].s, ir.x + u * 0.8f, ir.y, ir.height, 0, A.uiPx, items[i].on ? t.fg : al(t.fg, 90));
        if (!items[i].hint.empty()) {
            float room = ir.width - u * 1.6f - textW(items[i].s, 0, A.uiPx) - u * 1.0f;
            int px = (int)(u * 0.82f);
            labelR(fit(items[i].hint, std::max(u, room), 0, px), ir.x + ir.width - u * 0.8f, ir.y, ir.height, 0, px, items[i].on ? t.dim : al(t.dim, 90));
        }
        if (hv && A.click) { A.click = false; pick = items[i].id; }
    }
    if (pick == 0 && A.click) {
        A.click = false;
        if (CheckCollisionPointRec(A.mouse, r)) A.focusSet = true;   // a click on a disabled row changes nothing
        else ctxClose();
    }
    if (!pick) return;
    A.focusSet = true;   // the text box keeps its focus while its menu is used
    int kind = A.ctxKind, field = A.ctxField;
    std::string term = A.ctxTerm;
    ctxClose();
    if (kind == 1) { if (field <= 6) A.focus = field; editAction(field, pick); }
    else if (pick == 20) { copySel(); clearSel(); }
    else if (pick == 21) searchOnline(term);
    else if (pick == 22) selectAll();
}

void panelFind() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.0f, fh = u * 2.3f;
    Rectangle r = beginPanel(P_FIND, u * 32, pad * 2 + fh + u * 1.8f);
    float x = r.x + pad, y = r.y + pad;
    float counterW = u * 6.5f, ab = fh;
    Rectangle fr{x, y, r.width - pad * 2 - (ab * 2 + u * 0.3f) - counterW - u * 0.5f, fh};
    rr(fr, u * 0.5f, al(t.fg, 10));
    rrl(fr, u * 0.5f, std::max(1.5f, A.dpi * 1.5f), t.accent);
    float tx = fr.x + u * 0.8f, tw = fr.width - u * 1.6f;
    if (A.findQ.empty()) label("Find in chapter", tx, fr.y, fh, 0, A.uiPx, al(t.dim, 210));
    editField(7, A.findQ, fr, tx, tw, 0.2f);
    Rectangle up{r.x + r.width - pad - ab * 2 - u * 0.3f, y, ab, fh}, dn{r.x + r.width - pad - ab, y, ab, fh};
    if (iconBtn(up, 0)) stepMatch(-1);
    if (iconBtn(dn, 2)) stepMatch(1);
    std::string cnt;
    if (!A.findQ.empty()) cnt = A.matches.empty() ? "No results" : std::to_string(A.curMatch + 1) + " / " + std::to_string(A.matches.size());
    labelR(cnt, up.x - u * 0.5f, y, fh, 0, A.uiPx, A.matches.empty() && !A.findQ.empty() ? t.accent : t.dim);
    label("Enter next  \xC2\xB7  Shift+Enter previous  \xC2\xB7  Ctrl+V paste  \xC2\xB7  Esc close", x, y + fh + u * 0.2f, u * 1.5f, 0, (int)(u * 0.78f), t.dim);
    endPanel(r, y + fh + u * 1.7f);
}

void panelLib() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.1f, row = u * 2.3f, bh = u * 2.4f;
    std::vector<int> mi;
    for (size_t i = 0; i < A.marks.size(); ++i) if (A.book && samePath(A.marks[i].path, A.bookPath)) mi.push_back((int)i);
    std::vector<int> rec;
    for (size_t i = 0; i < A.saved.size(); ++i) if (A.saved[i].last > 0) rec.push_back((int)i);
    std::sort(rec.begin(), rec.end(), [](int a, int b) { return A.saved[a].last > A.saved[b].last; });
    if (rec.size() > 8) rec.resize(8);
    size_t nRec = rec.size();
    float h = pad + (A.book ? bh + u * 0.5f : 0.0f) + bh + u * 0.7f + row * (A.book ? 2.0f : 1.0f) + u * 0.9f;
    if (A.book) h += row + u * 0.5f + u * 1.7f + bh + u * 0.4f + std::max<size_t>(1, mi.size()) * row + u * 0.9f;
    h += u * 1.7f + std::max<size_t>(1, nRec) * row + pad;
    Rectangle r = beginPanel(P_LIB, u * 26, h);
    float x = r.x + pad, iw = r.width - pad * 2, y = r.y + pad - A.pScroll;

    if (A.book) {
        rr(Rectangle{x, y, iw, bh}, u * 0.6f, inR(Rectangle{x, y, iw, bh}) ? t.accent : al(t.accent, 225));
        labelC("Home  -  recent books and categories    Esc", x + iw / 2, y, bh, ST_BOLD, A.uiPx, t.bg);
        if (inR(Rectangle{x, y, iw, bh})) { A.hand = true; if (A.click) { A.click = false; defer([] { goHome(); autoScan(); }); } }
        y += bh + u * 0.5f;
    }
    if (btnO(Rectangle{x, y, iw, bh}, "Open file...    Ctrl+O")) { defer([] { closePanel(); openDialog(); }); }
    y += bh + u * 0.65f;
    float gap = u * 0.35f, half = (iw - gap) / 2;
    if (A.book) {
        if (btnO(Rectangle{x, y, half, row}, "Copy to Books")) defer([] { putCurrentBookInBooks(false); });
        if (btnO(Rectangle{x + half + gap, y, half, row}, "Move to Books")) defer([] { putCurrentBookInBooks(true); });
        y += row + u * 0.45f;
    }
    if (btnO(Rectangle{x, y, half, row}, "Export backup")) defer([] { exportBackup(); });
    if (btnO(Rectangle{x + half + gap, y, half, row}, "Restore backup")) defer([] { restoreBackup(); });
    y += row + u * 0.9f;

    if (A.book) {
        section("BOOKMARKS", x, y);
        y += u * 1.7f;
        if (btnO(Rectangle{x, y, iw, bh}, "+  Bookmark this spot    B")) addMark();
        y += bh + u * 0.4f;
        if (mi.empty()) { label("No bookmarks yet", x + u * 0.4f, y, row, 0, A.uiPx, t.dim); y += row; }
        for (int idx : mi) {
            Rectangle rr_{x, y, iw, row}, xr{x + iw - row, y, row, row};
            bool hv = inR(rr_), hx = inR(xr);
            if (hv) A.hand = true;
            if (hv) rr(rr_, u * 0.4f, al(t.fg, 18));
            label(fit(A.marks[idx].label, iw - row - u * 0.8f, 0, A.uiPx), x + u * 0.4f, y, row, 0, A.uiPx, t.fg);
            float cx = xr.x + xr.width / 2, cy = xr.y + xr.height / 2, s = u * 0.32f;
            Color xc = hx ? t.accent : t.dim;
            DrawLineEx(Vector2{cx - s, cy - s}, Vector2{cx + s, cy + s}, std::max(1.5f, A.dpi * 1.5f), xc);
            DrawLineEx(Vector2{cx - s, cy + s}, Vector2{cx + s, cy - s}, std::max(1.5f, A.dpi * 1.5f), xc);
            if (A.click && hx) { A.click = false; defer([idx] { if (idx < (int)A.marks.size()) A.marks.erase(A.marks.begin() + idx); saveState(); }); }
            else if (A.click && hv) {
                A.click = false;
                int ch = A.marks[idx].chap;
                float fr = A.marks[idx].frac;
                defer([ch, fr] { closePanel(); openChapter(ch, fr); saveState(); });
            }
            y += row;
        }
        y += u * 0.9f;
    }

    section("RECENT BOOKS", x, y);
    y += u * 1.7f;
    if (rec.empty()) { label("Nothing yet", x + u * 0.4f, y, row, 0, A.uiPx, t.dim); y += row; }
    for (size_t i = 0; i < nRec; ++i) {
        const Recent& e = A.saved[rec[i]];
        Rectangle rr_{x, y, iw, row};
        bool hv = inR(rr_), cur = A.book && samePath(e.path, A.bookPath);
        if (hv) { A.hand = true; rr(rr_, u * 0.4f, al(t.fg, 18)); }
        char pc[16];
        snprintf(pc, sizeof pc, "%d%%", (int)(e.prog * 100));
        labelR(pc, x + iw - u * 0.4f, y, row, 0, (int)(u * 0.85f), t.dim);
        label(fit(e.title, iw - u * 4, cur ? ST_BOLD : 0, A.uiPx), x + u * 0.4f, y, row, cur ? ST_BOLD : 0, A.uiPx, cur ? t.accent : t.fg);
        if (hv && A.click) { A.click = false; std::string p = e.path; defer([p] { openBook(p); }); }
        y += row;
    }
    endPanel(r, y);
}

void panelInfo() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.2f, row = u * 2.2f;
    const Epub& b = *A.book;
    std::vector<std::pair<std::string, std::string>> rows;
    rows.push_back({"Title", b.title});
    if (!b.author.empty()) rows.push_back({"Author", b.author});
    if (!b.publisher.empty()) rows.push_back({"Publisher", b.publisher});
    if (!b.language.empty()) rows.push_back({"Language", b.language});
    {
        pages::Where w = bookWhere();
        rows.push_back({"Pages", std::to_string(w.page) + " / " + std::to_string(w.totalPages)});
        rows.push_back({"Chapters", std::to_string(w.chapter) + " / " + std::to_string(w.totalChapters)});
    }
    rows.push_back({"File size", fmtBytes(A.bookBytes)});
    rows.push_back({"This chapter", "screen " + std::to_string(curPage()) + " of " + std::to_string(pageCount())});
    rows.push_back({"Progress", std::to_string((int)(progress() * 100)) + "% read"});
    rows.push_back({"Location", A.bookPath});
    Rectangle r = beginPanel(P_INFO, u * 28, pad * 2 + row * rows.size() + u * 0.5f);
    float x = r.x + pad, iw = r.width - pad * 2, y = r.y + pad - A.pScroll, kw = u * 7.5f;
    for (size_t i = 0; i < rows.size(); ++i) {
        label(rows[i].first, x, y, row, 0, (int)(u * 0.88f), t.dim);
        std::string v = rows[i].first == "Location" ? fitTail(rows[i].second, iw - kw, 0, A.uiPx) : fit(rows[i].second, iw - kw, i == 0 ? ST_BOLD : 0, A.uiPx);
        label(v, x + kw, y, row, i == 0 ? ST_BOLD : 0, A.uiPx, t.fg);
        y += row;
    }
    endPanel(r, y);
}

void panelHelp() {
    const Theme& t = TH();
    static const char* K[][2] = {
        {"Space  PgDn  Right", "Page down (hold to repeat)"}, {"PgUp  Shift+Space  Left", "Page up (hold to repeat)"},
        {"Up  Down  J  K", "Scroll"}, {"Home  End", "Chapter start / end"},
        {"N  ]    P  [", "Next / previous chapter"}, {"T  Tab", "Contents"},
        {"G", "Go to chapter / page"}, {"Ctrl+F  /", "Find in chapter"},
        {"B", "Bookmark this spot"}, {"L", "Library: bookmarks, recent"},
        {"V  S  I", "View, text settings, book info"}, {"Ctrl+O", "Open file"},
        {"Drag  Double-click", "Select text / word"}, {"Ctrl+C  Ctrl+A", "Copy / select all"},
         {"Right-click text", "Copy, or search online (define)"}, {"Ctrl+D", "Search the selection online"},
         {"Ctrl+A  Z  X  C  V", "Text boxes: select, undo, paste"},
        {"+  -  0", "Text size"}, {"D  F", "Next theme / serif-sans"},
        {"W", "Pages: single / dual / auto"}, {"Esc (in a book)", "Back to Home"}, {"Ctrl+,", "Settings"}, {"Backspace  Alt+Left", "Back after following a link"}, {"/  Ctrl+F (Home)", "Search the library"}, {"M", "Pin top bar"}, {"F11", "Fullscreen (Esc leaves)"}, {"Esc", "Close menu; on Home, quit"}, {"Q", "Quit"},
    };
    int n = (int)(sizeof K / sizeof K[0]);
    float u = A.uiPx, pad = u * 1.2f, row = u * 1.85f;
    Rectangle r = beginPanel(P_HELP, u * 40, pad * 2 + row * n);
    float x = r.x + pad, y = r.y + pad - A.pScroll;
    for (int i = 0; i < n; ++i) {
        label(K[i][0], x, y, row, 0, A.uiPx, t.accent);
        label(K[i][1], x + r.width * 0.5f - pad, y, row, 0, A.uiPx, t.fg);
        y += row;
    }
    endPanel(r, y);
}

void drawEmpty() {
    const Theme& t = TH();
    float u = A.uiPx;
    float cy = A.H * 0.38f;
    if (A.logo.id) {
        float s = u * 7.5f;
        DrawTexturePro(A.logo, Rectangle{0, 0, (float)A.logo.width, (float)A.logo.height},
                       Rectangle{(A.W - s) / 2, cy - u * 9.5f, s, s}, Vector2{0, 0}, 0, WHITE);
    }
    labelC("epubr", A.W / 2.0f, cy - u * 2.2f, u * 3, ST_BOLD, (int)(u * 2.2f), t.fg);
    labelC("Drop an .epub file or a folder here, or", A.W / 2.0f, cy + u * 0.6f, u * 2, 0, A.uiPx, t.dim);
    float bw = u * 12, bh = u * 2.8f;
    Rectangle b{(A.W - bw) / 2, cy + u * 3.0f, bw, bh};
    bool hv = inR(b);
    if (hv) A.hand = true;
    rr(b, u * 0.7f, hv ? t.accent : al(t.accent, 230));
    labelC("Open book...", b.x + b.width / 2, b.y, b.height, ST_BOLD, A.uiPx, t.bg);
    if (hv && A.click) { A.click = false; defer([] { openDialog(); }); }
    Rectangle b2{(A.W - bw) / 2, b.y + bh + u * 0.8f, bw, bh};
    if (btnO(b2, "Add folder...")) defer([] { folderDialog(); });
    float y = b2.y + bh + u * 2.4f;
    if (!A.saved.empty()) {
        labelC("RECENT", A.W / 2.0f, y, u * 1.6f, ST_BOLD, (int)(u * 0.8f), t.dim);
        y += u * 1.9f;
        float rw = std::min<float>(u * 30, A.W - u * 4), row = u * 2.4f;
        for (size_t i = 0; i < std::min<size_t>(A.saved.size(), 6); ++i) {
            Rectangle rc{(A.W - rw) / 2, y, rw, row};
            bool h2 = inR(rc);
            if (h2) { A.hand = true; rr(rc, u * 0.5f, al(t.fg, 16)); }
            labelC(fit(A.saved[i].title, rw - u * 2, 0, A.uiPx), A.W / 2.0f, y, row, 0, A.uiPx, t.fg);
            if (h2 && A.click) { A.click = false; std::string p = A.saved[i].path; defer([p] { openBook(p); }); }
            y += row;
        }
    }
    if (!A.err.empty()) labelC(fit(A.err, A.W - u * 2, 0, A.uiPx), A.W / 2.0f, A.H - u * 4, u * 2, 0, A.uiPx, t.accent);
}

// ---------------------------------------------------------------- home screen
std::vector<std::string> wrapText(const std::string& s, float maxW, int st, int px, int maxLines) {
    std::vector<std::string> lines;
    std::string cur, word;
    std::stringstream ss(s);
    while (ss >> word) {
        std::string test = cur.empty() ? word : cur + " " + word;
        if (textW(test, st, px) <= maxW) cur = test;
        else {
            if (!cur.empty()) lines.push_back(cur);
            cur = fit(word, maxW, st, px);
        }
    }
    if (!cur.empty()) lines.push_back(cur);
    if ((int)lines.size() > maxLines) {
        lines.resize(maxLines);
        std::string& l = lines.back();
        while (!l.empty() && textW(l + "\xE2\x80\xA6", st, px) > maxW) utf8Pop(l);
        l += "\xE2\x80\xA6";
    }
    return lines;
}

std::string agoText(long long t) {
    if (t <= 0) return "";
    long long d = ((long long)time(nullptr) - t) / 86400;
    if (d <= 0) return "today";
    if (d == 1) return "yesterday";
    if (d < 60) return std::to_string(d) + " days ago";
    return std::to_string(d / 30) + " months ago";
}

std::string seriesText(const Recent& e) {  // "Sub > Sub-sub  #3", relative to the series being browsed
    if (e.series.empty()) return "";
    auto parts = seriesParts(e.series);
    size_t skip = 0;
    if (A.hDim == 3 && !A.hVal.empty() && A.hVal[0] != '#') skip = std::min(parts.size(), seriesParts(A.hVal).size());
    std::string t;
    for (size_t i = skip; i < parts.size(); ++i) { if (!t.empty()) t += " > "; t += parts[i]; }
    char b[24] = "";
    if (e.seriesNo > 0) snprintf(b, sizeof b, "#%g", e.seriesNo);
    if (t.empty()) return b;
    return b[0] ? t + "  " + b : t;
}

// A cover prepared by a background thread (covers.h) goes into the cache here: the pixels are uploaded to the graphics
// card (this must happen on the main thread) and older library entries get the metadata the book was just read for.
// A book that failed to give a picture is cached without a texture, so it is not tried again and shows a generated cover.
void installCover(covers::Result& r) {
    Recent* rec = findRec(r.path);
    if (!rec || A.covers.count(r.path)) { std::free(r.pixels); r.pixels = nullptr; return; }   // removed from the library meanwhile, or already there
    for (auto& w : r.warnings) elog::warnOnce(w.first, w.second);
    if (r.opened) {
        if (rec->authors.empty()) rec->authors = r.authors;    // fill in older library entries
        if (rec->series.empty() && !r.series.empty() && rec->added == 0) { rec->series = r.series; rec->seriesNo = r.seriesNo; }
    }
    Texture2D t{};
    if (r.pixels) {
        Image im{};
        im.data = r.pixels;
        im.width = r.width;
        im.height = r.height;
        im.mipmaps = 1;
        im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        t = LoadTextureFromImage(im);
        if (t.id) SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
        else elog::warnOnce("covertex:" + pu::key(r.path), "Cover of \"" + rec->title + "\" decoded but could not be uploaded to the graphics card: a generated cover is shown");
        std::free(r.pixels);
        r.pixels = nullptr;
    }
    CoverTex& c = A.covers[r.path];
    c.t = t; c.used = A.frame;
}

// The texture of a book's cover, or null while there is none yet (the card then shows a generated cover). A missing cover
// is not loaded here: the book is added to this frame's wish list, drawHome hands the list to the background threads, and
// pumpCovers installs the result a little later.
const Texture2D* coverTex(Recent& e) {
    auto it = A.covers.find(e.path);
    if (it != A.covers.end()) { it->second.used = A.frame; return it->second.t.id ? &it->second.t : nullptr; }
    if (!A.shotPath.empty()) {   // dev screenshot: the one frame must show every cover, so prepare it right here
        covers::Result r;
        covers::build(e.path, e.title, r);
        installCover(r);
        auto j = A.covers.find(e.path);
        return j != A.covers.end() && j->second.t.id ? &j->second.t : nullptr;
    }
    A.coverWant.emplace_back(e.path, e.title);
    return nullptr;
}

// Once per pass of the program loop: takes the covers the threads have finished and uploads them, a few milliseconds at most
// per pass so a burst of arrivals cannot stall a frame.
void pumpCovers() {
    if (A.book) covers::want({});   // reading: the library needs nothing prepared
    double t0 = GetTime();
    covers::Result r;
    bool any = false;
    while (covers::poll(r)) {
        installCover(r);
        any = true;
        if (GetTime() - t0 > 0.004) break;
    }
    if (any && !A.book) A.dirty = true;
    A.coverPending = covers::busy() > 0;
}

// Keeps GPU memory bounded on huge libraries: when more than COVER_CACHE covers are loaded, the least recently drawn go
// first (a cover drawn last frame is never dropped). Dropping them in map order instead made covers that were still
// wanted reload, and every reload re-reads the book and decodes its cover again.
void evictCovers() {
    const int COVER_CACHE = 160;
    std::vector<std::pair<long long, std::string>> byAge;
    for (auto& kv : A.covers) if (kv.second.t.id && kv.second.used + 1 < A.frame) byAge.emplace_back((long long)kv.second.used, kv.first);
    int loaded = 0;
    for (auto& kv : A.covers) if (kv.second.t.id) ++loaded;
    if (loaded <= COVER_CACHE) return;
    std::sort(byAge.begin(), byAge.end());
    for (auto& a : byAge) {
        if (loaded <= COVER_CACHE) break;
        auto it = A.covers.find(a.second);
        if (it == A.covers.end()) continue;
        UnloadTexture(it->second.t);
        A.covers.erase(it);
        --loaded;
    }
}

void drawCover(Recent& e, Rectangle r, bool missing) {
    const Theme& t = TH();
    float u = A.uiPx;
    rr(Rectangle{r.x, r.y + u * 0.25f, r.width, r.height}, u * 0.3f, Color{0, 0, 0, 40});
    const Texture2D* tx = missing ? nullptr : coverTex(e);
    if (tx) {
        float ta = (float)tx->width / tx->height, ra = r.width / r.height;
        Rectangle src{0, 0, (float)tx->width, (float)tx->height};
        if (ta > ra) { src.width = tx->height * ra; src.x = (tx->width - src.width) / 2; }
        else { src.height = tx->width / ra; src.y = (tx->height - src.height) / 2; }
        DrawTexturePro(*tx, src, r, Vector2{0, 0}, 0, WHITE);
    } else {
        static const Color PAL[6] = {{92, 110, 140, 255}, {140, 98, 86, 255}, {96, 128, 106, 255},
                                     {132, 110, 146, 255}, {150, 124, 78, 255}, {84, 120, 128, 255}};
        Color c = PAL[std::hash<std::string>{}(e.title) % 6];
        fill(r.x, r.y, r.width, r.height, c);
        fill(r.x, r.y, u * 0.5f, r.height, Color{0, 0, 0, 36});
        int px = std::max(9, (int)(u * 1.0f));
        auto ls = wrapText(e.title, r.width - u * 2.2f, ST_BOLD, px, 5);
        float y = r.y + u * 1.4f, lh = px * 1.35f;
        for (auto& l : ls) { labelC(l, r.x + r.width / 2 + u * 0.2f, y, lh, ST_BOLD, px, WHITE); y += lh; }
        if (!e.authors.empty()) {
            int ap = std::max(8, (int)(u * 0.8f));
            labelC(fit(authorText(e), r.width - u * 2.2f, 0, ap), r.x + r.width / 2 + u * 0.2f, r.y + r.height - u * 2.6f, u * 1.6f, 0, ap, Color{255, 255, 255, 215});
        }
    }
    DrawRectangleLinesEx(r, 1, al(t.dim, 90));
    if (missing) fill(r.x, r.y, r.width, r.height, al(t.bg, 170));
}

void progressBar(float x, float y, float w, float v) {
    const Theme& t = TH();
    float h = std::max(3.0f, A.uiPx * 0.28f);
    rr(Rectangle{x, y, w, h}, h / 2, al(t.dim, 70));
    if (v > 0.002f) rr(Rectangle{x, y, std::max(h, w * std::min(1.0f, v)), h}, h / 2, t.accent);
}

void openCard(const std::string& p) { defer([p] { openBook(p); }); }

void drawCard(Recent& e, Rectangle r, float coverH) {
    const Theme& t = TH();
    float u = A.uiPx;
    bool missing = e.miss < 0 ? !libFileExists(e) : e.miss == 1;
    Rectangle cr{r.x, r.y, r.width, coverH};
    bool hv = inR(r);
    drawCover(e, cr, missing);
    if (hv) A.hand = true;
    int st = statusOf(e);
    if (st == 2 || missing) {
        const char* s = missing ? "Missing" : "Done";
        float w = textW(s, ST_BOLD, (int)(u * 0.78f)) + u * 1.1f, h = u * 1.5f;
        Rectangle b{cr.x + u * 0.5f, cr.y + cr.height - h - u * 0.5f, w, h};
        rr(b, h / 2, missing ? Color{176, 60, 50, 235} : al(t.accent, 235));
        labelC(s, b.x + w / 2, b.y, h, ST_BOLD, (int)(u * 0.78f), WHITE);
    }
    float by = cr.y + cr.height + u * 0.5f;
    progressBar(r.x, by, r.width, e.prog);
    float ty = by + u * 0.7f, lh = u * 1.4f;
    auto ls = wrapText(e.title, r.width, ST_BOLD, A.uiPx, 2);
    for (auto& l : ls) { label(l, r.x, ty, lh, ST_BOLD, A.uiPx, t.fg); ty += lh; }
    if (ls.size() < 2) ty += lh;
    int sp = (int)(u * 0.85f);
    if (!e.authors.empty()) label(fit(authorText(e), r.width, 0, sp), r.x, ty, lh, 0, sp, t.dim);
    ty += lh;
    std::string extra = seriesText(e);
    if (extra.empty()) extra = e.cat;
    if (!extra.empty()) label(fit(extra, r.width, 0, sp), r.x, ty, lh, 0, sp, al(t.accent, 230));

    float mb = u * 2.0f;  // "..." button, on hover
    Rectangle mr{cr.x + cr.width - mb - u * 0.4f, cr.y + u * 0.4f, mb, mb};
    bool hm = inR(mr);
    if (hv || hm) {
        rr(mr, mb / 2, hm ? t.accent : Color{0, 0, 0, 150});
        for (int i = -1; i <= 1; ++i) DrawCircleV(Vector2{mr.x + mb / 2 + i * u * 0.5f, mr.y + mb / 2}, u * 0.17f, WHITE);
        if (hm) A.hand = true;
    }
    if (hm && A.click) { A.click = false; openMenuFor(e.path, Vector2{mr.x, mr.y + mb}); }
    else if (hv && A.rclick) { A.rclick = false; openMenuFor(e.path, A.mouse); }
    else if (hv && A.click) { A.click = false; openCard(e.path); }
}

void field(Rectangle r, std::string& s, int id, const char* ph, float rightPad = 0) {
    const Theme& t = TH();
    float u = A.uiPx;
    bool foc = A.focus == id, hv = inR(r);
    if (hv) A.hand = true;
    rr(r, u * 0.6f, al(t.fg, 12));
    rrl(r, u * 0.6f, std::max(1.0f, A.dpi) * (foc ? 1.6f : 1.0f), foc ? t.accent : al(t.dim, 110));
    float tx = r.x + u * 0.9f, tw = r.width - u * 1.8f - rightPad;
    if (s.empty()) label(ph, tx, r.y, r.height, 0, A.uiPx, al(t.dim, 200));
    if (foc) { editField(id, s, r, tx, tw); return; }
    if (!s.empty()) label(fitTail(s, tw, 0, A.uiPx), tx, r.y, r.height, 0, A.uiPx, t.fg);
    if (hv && (A.click || A.rclick)) {   // gives the box the focus; the click also places the caret (a long text that is cut short shows its end, so the caret goes there)
        bool right = !A.click;
        A.click = false; A.rclick = false;
        A.focus = id;
        edSync(id, s);
        std::vector<int> b;
        std::vector<float> xs;
        textedit::layout(s, [](uint32_t cp) { return A.fonts.adv(0, A.uiPx, cp); }, b, xs);
        edOf(id).st.scrollX = 0;
        edPointer(id, s, b, xs, tx, right ? 2 : 1, xs.back() <= tw);
    }
}

const char* SORTS[5] = {"Recent", "Added", "Title", "Author", "Progress"};
const char* DIMS[4] = {"Status", "Category", "Tags", "Series"};

bool lessBook(const Recent& x, const Recent& y, bool bySeries) {
    if (bySeries) {  // series first, in reading order; unseries'd books last
        if (x.series.empty() != y.series.empty()) return y.series.empty();
        int c = cmpSeries(x.series, y.series);
        if (c) return c < 0;
        float nx = x.seriesNo > 0 ? x.seriesNo : 1e9f, ny = y.seriesNo > 0 ? y.seriesNo : 1e9f;  // unnumbered books last
        if (nx != ny) return nx < ny;
        return natCmp(x.title, y.title) < 0;
    }
    switch (A.sortMode) {
        case 1: if (x.added != y.added) return x.added > y.added; break;
        case 2: return lc(x.title) < lc(y.title);
        case 3: { std::string a = lc(authorText(x)), b = lc(authorText(y)); if (a != b) return a < b; return lc(x.title) < lc(y.title); }
        case 4: if (x.prog != y.prog) return x.prog > y.prog; break;
        default: if (x.last != y.last) return x.last > y.last; break;
    }
    return lc(x.title) < lc(y.title);
}

float drawGrid(const std::vector<int>& idx, float x0, float y, float cw, float cardW, int cols, float gap, float coverH, float cardH) {
    float u = A.uiPx;
    for (size_t k = 0; k < idx.size(); ++k) {
        int c = (int)(k % cols), rw = (int)(k / cols);
        Rectangle r{x0 + c * (cardW + gap), y + rw * (cardH + u * 0.6f), cardW, cardH};
        if (r.y + r.height < 0 || r.y > A.H) {   // off screen: nothing is loaded for it now
            // ... but a card within half a screen is queued behind the visible ones, so a gentle scroll finds its cover ready
            float m = A.H * 0.5f;
            if (r.y + r.height >= -m && r.y <= A.H + m) {
                Recent& e = A.saved[idx[k]];
                if (e.miss != 1 && !A.covers.count(e.path)) A.coverAhead.emplace_back(e.path, e.title);
            }
            continue;
        }
        drawCard(A.saved[idx[k]], r, coverH);
    }
    (void)cw;
    return y + ((idx.size() + cols - 1) / cols) * (cardH + u * 0.6f);
}

void drawHome() {
    const Theme& t = TH();
    float u = A.uiPx;
    float cw = std::min<float>(A.W - u * 4, u * 72), x0 = (A.W - cw) / 2, gap = u * 1.4f;
    float y = barH() + u * 1.4f - A.hScroll;
    A.coverWant.clear();
    A.coverAhead.clear();
    Rectangle savedClip = A.clipR;
    A.clipR = Rectangle{0, barH(), (float)A.W, (float)A.H - barH()};  // content scrolls under the bar: inert there

    label("Library", x0, y, u * 3.0f, ST_BOLD, (int)(u * 1.9f), t.fg);
    {
        float bh = u * 2.4f, bw1 = u * 8.4f, bw2 = u * 8.6f, by = y + (u * 3.0f - bh) / 2;
        if (btnO(Rectangle{x0 + cw - bw1, by, bw1, bh}, "Open file")) defer([] { openDialog(); });
        if (btnO(Rectangle{x0 + cw - bw1 - bw2 - u * 0.5f, by, bw2, bh}, "Add folder")) defer([] { folderDialog(); });
        if (!A.importQ.empty()) {
            char b[48];
            snprintf(b, sizeof b, "Importing... %d left", (int)A.importQ.size());
            labelR(b, x0 + cw - bw1 - bw2 - u * 1.5f, by, bh, 0, (int)(u * 0.85f), t.dim);
        }
    }
    y += u * 4.0f;

    // search + sort
    {
        float h = u * 2.5f, sw = u * 11.5f;
        Rectangle sb{x0, y, cw - sw - u * 0.8f, h}, xb{sb.x + sb.width - h, sb.y, h, h};
        bool hx = !A.hsQuery.empty() && inR(xb);
        if (hx && A.click) { A.click = false; A.hsQuery.clear(); A.dirty = true; }
        field(sb, A.hsQuery, 1, "Search title, author, category, tag, series   /", A.hsQuery.empty() ? 0 : u * 2.2f);
        if (!A.hsQuery.empty()) {
            float cx = xb.x + h / 2, cy = xb.y + h / 2, s = u * 0.3f;
            Color xc = hx ? t.accent : t.dim;
            if (hx) A.hand = true;
            DrawLineEx(Vector2{cx - s, cy - s}, Vector2{cx + s, cy + s}, std::max(1.5f, A.dpi * 1.5f), xc);
            DrawLineEx(Vector2{cx - s, cy + s}, Vector2{cx + s, cy - s}, std::max(1.5f, A.dpi * 1.5f), xc);
        }
        if (btnO(Rectangle{x0 + cw - sw, y, sw, h}, std::string("Sort: ") + SORTS[A.sortMode])) { A.sortMode = (A.sortMode + 1) % 5; saveState(); }
    }
    y += u * 3.4f;

    // browse by: Status | Category | Tags | Series
    {
        float h = u * 2.4f, w = std::min(cw, u * 38);
        int c = segmented(Rectangle{x0, y, w, h}, {DIMS[0], DIMS[1], DIMS[2], DIMS[3]}, A.hDim);
        if (c >= 0 && c != A.hDim) { A.hDim = c; A.hVal.clear(); A.hScroll = A.hTarget = 0; A.dirty = true; }
    }
    y += u * 3.2f;

    std::string q = lc(A.hsQuery);
    std::vector<int> idx;
    for (size_t i = 0; i < A.saved.size(); ++i) if (matchesFilter(A.saved[i], q)) idx.push_back((int)i);
    bool bySeries = A.hDim == 3;
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return lessBook(A.saved[a], A.saved[b], bySeries); });

    // continue reading
    if (A.hDim == 0 && A.hVal.empty() && q.empty()) {
        int hero = -1;
        for (size_t i = 0; i < A.saved.size(); ++i) {
            const Recent& e = A.saved[i];
            if (e.last > 0 && statusOf(e) == 1 && (hero < 0 || e.last > A.saved[hero].last)) hero = (int)i;
        }
        if (hero >= 0 && libFileExists(A.saved[hero])) {
            Recent& e = A.saved[hero];
            section("CONTINUE READING", x0, y);
            y += u * 1.9f;
            Rectangle r{x0, y, cw, u * 12.0f};
            bool hv = inR(r);
            if (hv) A.hand = true;
            rr(r, u * 0.9f, hv ? al(t.fg, 14) : t.panel);
            rrl(r, u * 0.9f, std::max(1.0f, A.dpi), al(t.dim, 70));
            float ch = r.height - u * 1.6f;
            Rectangle cr{r.x + u * 0.8f, r.y + u * 0.8f, ch / 1.45f, ch};
            drawCover(e, cr, false);
            float tx = cr.x + cr.width + u * 1.5f, tw = r.x + r.width - tx - u * 1.2f, ty = r.y + u * 1.2f;
            auto ls = wrapText(e.title, tw, ST_BOLD, (int)(u * 1.45f), 2);
            for (auto& l : ls) { label(l, tx, ty, u * 2.0f, ST_BOLD, (int)(u * 1.45f), t.fg); ty += u * 2.0f; }
            if (!e.authors.empty()) { label(fit(authorText(e), tw, 0, A.uiPx), tx, ty, u * 1.8f, 0, A.uiPx, t.dim); ty += u * 1.8f; }
            char b[96];
            std::string ago = agoText(e.last);
            if (e.totalPages > 0 && e.totalChapters > 0)
                snprintf(b, sizeof b, "%d / %d  \xC2\xB7  ch %d / %d  \xC2\xB7  %d%%%s%s", std::max(1, e.lastPage), e.totalPages, e.chap + 1, e.totalChapters, (int)(e.prog * 100), ago.empty() ? "" : "  \xC2\xB7  ", ago.c_str());
            else snprintf(b, sizeof b, "Chapter %d  \xC2\xB7  %d%% read%s%s", e.chap + 1, (int)(e.prog * 100), ago.empty() ? "" : "  \xC2\xB7  ", ago.c_str());
            label(fit(b, tw, 0, (int)(u * 0.9f)), tx, r.y + r.height - u * 6.4f, u * 1.6f, 0, (int)(u * 0.9f), t.dim);
            progressBar(tx, r.y + r.height - u * 4.4f, tw, e.prog);
            Rectangle cb{tx, r.y + r.height - u * 3.5f, u * 9, u * 2.4f};
            bool hb = inR(cb);
            rr(cb, u * 0.6f, hb ? t.accent : al(t.accent, 225));
            labelC("Continue", cb.x + cb.width / 2, cb.y, cb.height, ST_BOLD, A.uiPx, t.bg);
            if (hb) A.hand = true;
            if (hv && A.click) { A.click = false; openCard(e.path); }
            y += r.height + u * 1.8f;
        }
    }

    // chips for the chosen dimension
    {
        struct Chip { std::string key, text; };
        float th = u * 2.2f, row = th + u * 0.4f;
        auto flowChips = [&](const std::vector<Chip>& chips, const std::string& activeKey) {
            float tx = x0;
            for (auto& c : chips) {
                float w = textW(c.text, 0, A.uiPx) + u * 1.8f;
                if (tx + w > x0 + cw && tx > x0) { tx = x0; y += row; }
                if (btn(Rectangle{tx, y, w, th}, c.text, activeKey == c.key)) { A.hVal = c.key; A.hScroll = A.hTarget = 0; A.dirty = true; }
                tx += w + u * 0.35f;
            }
            y += row;
        };
        if (A.hDim == 3) {
            // All series > Top > Sub > ... then the series directly inside the chosen one
            bool inPath = !A.hVal.empty() && A.hVal[0] != '#';
            std::vector<std::string> pre = inPath ? seriesParts(A.hVal) : std::vector<std::string>();
            auto under = [&](const std::string& path) { int n = 0; for (auto& e : A.saved) if (seriesUnder(e.series, path)) ++n; return n; };
            std::vector<Chip> crumbs;
            crumbs.push_back({"", "All  " + std::to_string(A.saved.size())});
            for (size_t i = 0; i < pre.size(); ++i) { std::string k = seriesJoin(pre, i + 1); crumbs.push_back({k, (i ? "> " : "") + pre[i] + "  " + std::to_string(under(k))}); }
            flowChips(crumbs, A.hVal.empty() ? "" : (inPath ? seriesJoin(pre, pre.size()) : A.hVal));
            std::vector<std::pair<std::string, int>> kids;  // child name (first spelling seen), books inside it
            int noSeries = 0;
            for (auto& e : A.saved) {
                auto parts = seriesParts(e.series);
                if (parts.empty()) { ++noSeries; continue; }
                if (!pre.empty() && !seriesUnder(e.series, A.hVal)) continue;
                if (parts.size() <= pre.size()) continue;
                const std::string& nm = parts[pre.size()];
                auto it = std::find_if(kids.begin(), kids.end(), [&](const std::pair<std::string, int>& k) { return lc(k.first) == lc(nm); });
                if (it == kids.end()) kids.push_back({nm, 1}); else ++it->second;
            }
            std::sort(kids.begin(), kids.end(), [](const std::pair<std::string, int>& a, const std::pair<std::string, int>& b) { return natCmp(a.first, b.first) < 0; });
            std::vector<Chip> sub;
            for (auto& k : kids) { std::string path = seriesJoin(pre, pre.size()); path += (path.empty() ? "" : ".") + k.first; sub.push_back({path, k.first + "  " + std::to_string(k.second)}); }
            if (!inPath && noSeries && !kids.empty()) sub.push_back({"#none", "No series  " + std::to_string(noSeries)});
            if (!sub.empty()) {
                if (inPath) { label("Inside " + fit(pre.back(), cw - u * 8, 0, (int)(u * 0.85f)), x0, y, u * 1.6f, 0, (int)(u * 0.85f), t.dim); y += u * 1.6f; }
                flowChips(sub, A.hVal);
            }
            if (A.saved.empty() || (kids.empty() && !inPath && A.hVal != "#none"))
                label("No series yet. Right-click a book (or press its ... button), choose Organize, and type a series like Cosmere.Mistborn.Era 1", x0, y, u * 1.8f, 0, (int)(u * 0.88f), t.dim), y += u * 1.8f;
            y += u * 1.0f;
        } else {
            std::vector<Chip> chips;
            auto count = [&](const std::string& key) {
                int n = 0;
                for (auto& e : A.saved) {
                    if (A.hDim == 0) { int st = statusOf(e); if (key.empty() || (key == "#reading" && st == 1) || (key == "#unread" && st == 0) || (key == "#finished" && st == 2)) ++n; }
                    else if (A.hDim == 1) { if (key.empty() || (key == "#none" ? e.cat.empty() : lc(e.cat) == lc(key))) ++n; }
                    else { if (key.empty() || (key == "#none" ? e.tags.empty() : hasTag(e, key))) ++n; }
                }
                return n;
            };
            auto add = [&](const std::string& key, const std::string& text) { chips.push_back({key, text + "  " + std::to_string(count(key))}); };
            add("", "All");
            bool onlyMissing = A.hDim == 2 && A.hVal == "#missing";  // the Missing view shows just All and Missing
            if (A.hDim == 2) { int nm = countMissing(); if (nm) chips.push_back({"#missing", "Missing  " + std::to_string(nm)}); }
            if (A.hDim == 0) { add("#reading", "Reading"); add("#unread", "Unread"); add("#finished", "Finished"); }
            else if (!onlyMissing) {
                for (auto& v : valuesOf(A.hDim)) add(v, v);
                if (!valuesOf(A.hDim).empty()) add("#none", A.hDim == 1 ? "Uncategorized" : "Untagged");
            }
            flowChips(chips, A.hVal);
            if (A.hDim != 0 && chips.size() == 1)
                label("Nothing here yet. Right-click a book (or press its ... button) and choose Organize.", x0, y, u * 1.8f, 0, (int)(u * 0.88f), t.dim), y += u * 1.8f;
            y += u * 1.0f;
        }
    }

    if (A.hDim == 2 && A.hVal == "#missing") {
        section("MISSING FILES   " + std::to_string(countMissing()), x0, y);
        y += u * 1.9f;
        label("These books are in your library, but their files are not where they were saved: moved, renamed, or on a drive that is not connected.", x0, y, u * 1.6f, 0, (int)(u * 0.85f), t.dim);
        y += u * 1.6f;
        label("Open a book's ... menu and choose Locate file to point it to the new place, or Remove from library.", x0, y, u * 1.6f, 0, (int)(u * 0.85f), t.dim);
        y += u * 2.4f;
    }

    // grid, grouped by category / series when browsing "All" in those views
    float cardW0 = u * 10.0f;
    int cols = std::max(1, (int)((cw + gap) / (cardW0 + gap)));
    float cardW = (cw - gap * (cols - 1)) / cols, coverH = cardW * 1.45f, cardH = coverH + u * 7.2f;
    if (idx.empty()) {
        labelC(A.saved.empty() ? "Nothing here yet" : "No books match", A.W / 2.0f, y + u * 2, u * 2.4f, 0, A.uiPx, t.dim);
        y += u * 6;
    } else if ((A.hDim == 1 && A.hVal.empty()) || (A.hDim == 3 && A.hVal != "#none")) {
        bool inPath = A.hDim == 3 && !A.hVal.empty();
        size_t depth = inPath ? seriesParts(A.hVal).size() : 0;
        // the group of a book: its category, or the series level just below the one being browsed ("" = this level itself)
        auto keyOf = [&](const Recent& r) -> std::string {
            if (A.hDim == 1) return r.cat;
            auto parts = seriesParts(r.series);
            return parts.size() > depth ? parts[depth] : std::string();
        };
        std::vector<std::string> names;
        for (int i : idx) {
            std::string g = keyOf(A.saved[i]);
            if (std::find_if(names.begin(), names.end(), [&](const std::string& n) { return lc(n) == lc(g); }) == names.end()) names.push_back(g);
        }
        bool ownFirst = inPath;  // books of the chosen series itself come before its sub-series
        std::sort(names.begin(), names.end(), [&](const std::string& a, const std::string& b) {
            if (a.empty() != b.empty()) return ownFirst ? a.empty() : b.empty();
            return natCmp(a, b) < 0;
        });
        bool oneOwnGroup = inPath && names.size() == 1 && names[0].empty();  // a leaf series: no heading needed
        for (auto& g : names) {
            std::vector<int> sub;
            for (int i : idx) if (lc(keyOf(A.saved[i])) == lc(g)) sub.push_back(i);
            if (!oneOwnGroup) {
                std::string head = g;
                if (g.empty()) head = inPath ? seriesParts(A.hVal).back() : (A.hDim == 1 ? "UNCATEGORIZED" : "NO SERIES");
                for (auto& ch : head) ch = (char)std::toupper((unsigned char)ch);
                section(head + "   " + std::to_string(sub.size()), x0, y);
                y += u * 2.0f;
            }
            y = drawGrid(sub, x0, y, cw, cardW, cols, gap, coverH, cardH) + u * 0.8f;
        }
    } else {
        y = drawGrid(idx, x0, y, cw, cardW, cols, gap, coverH, cardH);
    }
    y += u * 2.0f;

    A.clipR = savedClip;
    A.hContentH = y + A.hScroll;
    float maxS = std::max(0.0f, A.hContentH - A.H);
    if (A.hScroll > maxS) { A.hScroll = maxS; A.dirty = true; }
    if (A.hTarget > maxS) A.hTarget = maxS;
    A.coverWant.insert(A.coverWant.end(), A.coverAhead.begin(), A.coverAhead.end());   // visible first, then the ones just off screen
    covers::want(A.coverWant);   // replaces the last list: covers scrolled past before they started are never prepared
    evictCovers();
}

// card menu + organize dialog, drawn above everything
void chipFlow(const std::vector<std::string>& items, float w, int maxRows, std::vector<Rectangle>& out, int& rows, const std::vector<bool>* on = nullptr) {
    float u = A.uiPx, th = u * 2.0f, x = 0, y = 0;
    out.clear();
    rows = 1;
    (void)on;
    for (auto& s : items) {
        float cwid = std::min(w, textW(s, 0, A.uiPx) + u * 1.6f);
        if (x + cwid > w && x > 0) { x = 0; y += th + u * 0.3f; ++rows; }
        if (rows > maxRows) { out.push_back(Rectangle{0, 0, 0, 0}); continue; }
        out.push_back(Rectangle{x, y, cwid, th});
        x += cwid + u * 0.3f;
    }
    if (rows > maxRows) rows = maxRows;
}

std::vector<std::string> wrapChars(const std::string& s, float maxW, int maxLines) {
    std::vector<std::string> out;
    std::string cur;
    const char* p = s.data();
    const char* e = p + s.size();
    while (p < e) {
        const char* q = p;
        u8next(q, e);
        std::string ch(p, q);
        if (!cur.empty() && textW(cur + ch, 0, A.uiPx) > maxW) { out.push_back(cur); cur.clear(); }
        cur += ch;
        p = q;
    }
    if (!cur.empty()) out.push_back(cur);
    if ((int)out.size() > maxLines) { out.resize(maxLines); out.back() = fit(out.back() + "xxxxxxxx", maxW, 0, A.uiPx); }
    return out;
}

void openLinkNow() {
    std::string err, url = A.linkUrl;
    A.linkOn = false;
    A.dirty = true;
    if (!openUrl(url, err)) toast(err);
}

void drawModal() {
    const Theme& t = TH();
    float u = A.uiPx;
    if (A.resetOn) {
        fill(0, 0, A.W, A.H, Color{0, 0, 0, 110});
        float w = std::min<float>(u * 38, A.W - u * 2), pad = u * 1.4f, iw = w - pad * 2, bh = u * 2.5f, lh = u * 1.7f;
        char head[64];
        snprintf(head, sizeof head, "Reset library? (%d book%s)", (int)A.saved.size(), A.saved.size() == 1 ? "" : "s");
        auto msg = wrapText("This clears every book from epubr, with its categories, tags, series, reading position and bookmarks. Your .epub files are not deleted, and books in your Books folder are picked up again straight away. This cannot be undone.", iw, 0, A.uiPx, 6);
        float h = pad + u * 2.6f + msg.size() * lh + u * 1.2f + bh + pad;
        Rectangle r{(A.W - w) / 2, std::max(u, (A.H - h) / 2.4f), w, h};
        rr(r, u * 0.9f, t.panel);
        rrl(r, u * 0.9f, std::max(1.0f, A.dpi), al(t.dim, 90));
        float x = r.x + pad, y = r.y + pad;
        label(head, x, y, u * 2.6f, ST_BOLD, (int)(u * 1.2f), t.fg);
        y += u * 2.6f;
        for (auto& l : msg) { label(l, x, y, lh, 0, A.uiPx, t.dim); y += lh; }
        y += u * 1.2f;
        float bw = u * 12;
        Color red{200, 70, 60, 255};
        Rectangle ok{x + iw - bw, y, bw, bh}, cancel{x + iw - bw * 2 - u * 0.5f, y, bw, bh};
        bool hok = inR(ok);
        rr(ok, u * 0.6f, hok ? red : al(red, 225));
        labelC("Reset library", ok.x + ok.width / 2, ok.y, ok.height, ST_BOLD, A.uiPx, WHITE);
        if (hok) { A.hand = true; if (A.click) { A.click = false; A.resetOn = false; defer([] { resetLibrary(); }); return; } }
        if (btnO(cancel, "Cancel")) { A.resetOn = false; A.dirty = true; return; }
        label("Esc cancel", x, y, bh, 0, (int)(u * 0.82f), t.dim);
        if (A.click) { A.click = false; if (!CheckCollisionPointRec(A.mouse, r)) { A.resetOn = false; A.dirty = true; } }
        return;
    }
    if (A.linkOn) {
        fill(0, 0, A.W, A.H, Color{0, 0, 0, 110});
        float w = std::min<float>(u * 40, A.W - u * 2), pad = u * 1.4f, iw = w - pad * 2;
        auto lines = wrapChars(A.linkUrl, iw - u * 1.6f, 3);
        float lh = u * 1.7f, boxH = lines.size() * lh + u * 1.2f, bh = u * 2.5f;
        float h = pad + u * 2.6f + u * 3.6f + boxH + u * 1.2f + bh + pad;
        Rectangle r{(A.W - w) / 2, std::max(u, (A.H - h) / 2.4f), w, h};
        rr(r, u * 0.9f, t.panel);
        rrl(r, u * 0.9f, std::max(1.0f, A.dpi), al(t.dim, 90));
        float x = r.x + pad, y = r.y + pad;
        label("Open external link?", x, y, u * 2.6f, ST_BOLD, (int)(u * 1.2f), t.fg);
        y += u * 2.6f;
        auto msg = wrapText("This link leaves epubr and opens in your default app (browser or mail). Only continue if you trust where it goes.", iw, 0, A.uiPx, 3);
        for (auto& l : msg) { label(l, x, y, u * 1.7f, 0, A.uiPx, t.dim); y += u * 1.7f; }
        y += u * 0.5f;
        Rectangle box{x, y, iw, boxH};
        rr(box, u * 0.6f, al(t.fg, 12));
        for (size_t i = 0; i < lines.size(); ++i) label(lines[i], x + u * 0.8f, y + u * 0.6f + i * lh, lh, 0, A.uiPx, t.fg);
        y += boxH + u * 1.2f;
        float bw = u * 12;
        Rectangle ok{x + iw - bw, y, bw, bh}, cancel{x + iw - bw * 2 + u * 3.5f - u * 0.5f, y, bw - u * 3.5f, bh};
        bool hok = inR(ok);
        rr(ok, u * 0.6f, hok ? t.accent : al(t.accent, 225));
        labelC("Open link", ok.x + ok.width / 2, ok.y, ok.height, ST_BOLD, A.uiPx, t.bg);
        if (hok) { A.hand = true; if (A.click) { A.click = false; openLinkNow(); return; } }
        if (btnO(cancel, "Cancel")) { A.linkOn = false; A.dirty = true; return; }
        label("Enter open  \xC2\xB7  Esc cancel", x, y, bh, 0, (int)(u * 0.82f), t.dim);
        if (A.click) { A.click = false; if (!CheckCollisionPointRec(A.mouse, r)) { A.linkOn = false; A.dirty = true; } }
    }
    if (A.menuOn) {
        Recent* e = findRec(A.menuPath);
        if (!e) { closeMenu(); return; }
        struct Item { std::string s; int id; };
        std::vector<Item> items = {{"Open", 1}, {"Organize...", 2}, {statusOf(*e) == 2 ? "Mark as unread" : "Mark as finished", 3}};
        if (e->miss == 1) items.push_back({"Locate file...", 5});
        items.push_back({"Remove from library", 4});
        float w = u * 16, rowH = u * 2.4f, pad = u * 0.5f, h = items.size() * rowH + pad * 2;
        float x = std::clamp(A.menuPos.x, u, std::max(u, A.W - w - u)), y = std::clamp(A.menuPos.y, u, std::max(u, A.H - h - u));
        Rectangle r{x, y, w, h};
        for (int i = 4; i >= 1; --i)
            rr(Rectangle{r.x - i * u * 0.2f, r.y - i * u * 0.1f + u * 0.2f, r.width + i * u * 0.4f, r.height + i * u * 0.4f}, u * 0.8f + i * u * 0.2f, Color{0, 0, 0, 12});
        rr(r, u * 0.8f, t.panel);
        rrl(r, u * 0.8f, std::max(1.0f, A.dpi), al(t.dim, 90));
        int pick = 0;
        for (size_t i = 0; i < items.size(); ++i) {
            Rectangle ir{r.x + pad, r.y + pad + i * rowH, r.width - pad * 2, rowH};
            bool hv = inR(ir);
            if (hv) { A.hand = true; rr(ir, u * 0.5f, al(t.fg, 20)); }
            label(items[i].s, ir.x + u * 0.8f, ir.y, ir.height, 0, A.uiPx, items[i].id == 4 ? Color{200, 70, 60, 255} : t.fg);
            if (hv && A.click) { A.click = false; pick = items[i].id; }
        }
        std::string p = A.menuPath;
        if (pick == 0 && A.click) { A.click = false; closeMenu(); }  // click outside
        if (pick == 1) { closeMenu(); openCard(p); }
        else if (pick == 2) { openEdit(p); }
        else if (pick == 3) {
            if (statusOf(*e) == 2) { e->prog = 0; e->chap = 0; e->frac = 0; } else e->prog = 1;
            saveState(); closeMenu();
        } else if (pick == 4) { closeMenu(); removeBook(p); }
        else if (pick == 5) { closeMenu(); defer([p] { locateFile(p); }); }
    }
    if (A.editOn) {
        Recent* e = findRec(A.editPath);
        if (!e) { closeEdit(); return; }
        fill(0, 0, A.W, A.H, Color{0, 0, 0, 100});
        float w = std::min<float>(u * 40, A.W - u * 2), pad = u * 1.4f, iw = w - pad * 2, fh = u * 2.6f, lab = u * 1.8f;
        std::vector<std::string> cats = valuesOf(1), tags = valuesOf(2), sers;
        for (auto& v : valuesOf(3)) if (A.edSeries.empty() || lc(v).compare(0, A.edSeries.size(), lc(A.edSeries)) == 0) sers.push_back(v);  // follows what is typed
        std::vector<Rectangle> rc, rt, rs;
        int nc, nt, ns;
        chipFlow(cats, iw, 2, rc, nc);
        chipFlow(tags, iw, 2, rt, nt);
        chipFlow(sers, iw, 2, rs, ns);
        auto blockH = [&](int rows) { return rows == 0 ? 0.0f : rows * (u * 2.0f + u * 0.3f) + u * 0.2f; };
        float h = pad + u * 2.6f + (lab + fh + blockH(cats.empty() ? 0 : nc) + u * 0.7f) + (lab + fh + blockH(tags.empty() ? 0 : nt) + u * 0.7f) +
                  (lab + fh + blockH(sers.empty() ? 0 : ns) + u * 0.9f) + u * 2.6f + pad;
        Rectangle r{(A.W - w) / 2, std::max(u, (A.H - h) / 2.4f), w, h};
        rr(r, u * 0.9f, t.panel);
        rrl(r, u * 0.9f, std::max(1.0f, A.dpi), al(t.dim, 90));
        float x = r.x + pad, y = r.y + pad;
        label("Organize", x, y, u * 2.6f, ST_BOLD, (int)(u * 1.2f), t.fg);
        labelR(fit(e->title, iw - u * 8, 0, A.uiPx), x + iw, y, u * 2.6f, 0, A.uiPx, t.dim);
        y += u * 2.6f;

        section("CATEGORY  (one shelf per book)", x, y); y += lab;
        field(Rectangle{x, y, iw, fh}, A.edCat, 2, "e.g. Fantasy, Non-fiction, Study"); y += fh + u * 0.2f;
        for (size_t i = 0; i < cats.size(); ++i) {
            if (rc[i].width == 0) continue;
            Rectangle c{x + rc[i].x, y + rc[i].y, rc[i].width, rc[i].height};
            if (btnBase(c, fit(cats[i], c.width, 0, A.uiPx), lc(A.edCat) == lc(cats[i]), true, 0)) { A.edCat = cats[i]; A.dirty = true; }
        }
        y += blockH(cats.empty() ? 0 : nc) + u * 0.7f;

        section("TAGS  (comma separated, as many as you like)", x, y); y += lab;
        field(Rectangle{x, y, iw, fh}, A.edTags, 3, "e.g. favorite, to-reread, sci-fi"); y += fh + u * 0.2f;
        {
            auto cur = splitTags(A.edTags);
            for (size_t i = 0; i < tags.size(); ++i) {
                if (rt[i].width == 0) continue;
                Rectangle c{x + rt[i].x, y + rt[i].y, rt[i].width, rt[i].height};
                bool on = false;
                for (auto& v : cur) if (lc(v) == lc(tags[i])) on = true;
                if (btnBase(c, fit(tags[i], c.width, 0, A.uiPx), on, true, 0)) {
                    std::vector<std::string> nv;
                    for (auto& v : cur) if (lc(v) != lc(tags[i])) nv.push_back(v);
                    if (!on) nv.push_back(tags[i]);
                    A.edTags = joinTags(nv);
                    A.dirty = true;
                }
            }
        }
        y += blockH(tags.empty() ? 0 : nt) + u * 0.7f;

        section("SERIES  (use a dot for sub-series: Cosmere.Mistborn.Era 1)  AND  NUMBER", x, y); y += lab;
        float nw = u * 7;
        field(Rectangle{x, y, iw - nw - u * 0.6f, fh}, A.edSeries, 4, "e.g. The Expanse");
        field(Rectangle{x + iw - nw, y, nw, fh}, A.edNo, 5, "#");
        y += fh + u * 0.2f;
        for (size_t i = 0; i < sers.size(); ++i) {
            if (rs[i].width == 0) continue;
            Rectangle c{x + rs[i].x, y + rs[i].y, rs[i].width, rs[i].height};
            bool on = lc(A.edSeries) == lc(sers[i]);
            if (btnBase(c, fit(sers[i], c.width, 0, A.uiPx), on, true, 0)) {
                A.edSeries = sers[i];
                if (A.edNo.empty()) {  // suggest the next number
                    float mx = 0;
                    for (auto& b : A.saved) if (lc(b.series) == lc(sers[i]) && b.path != A.editPath) mx = std::max(mx, b.seriesNo);
                    char nb[24];
                    snprintf(nb, sizeof nb, "%g", mx + 1);
                    A.edNo = nb;
                }
                A.dirty = true;
            }
        }
        y += blockH(sers.empty() ? 0 : ns) + u * 0.9f;

        float bh = u * 2.5f, bw = u * 9;
        rr(Rectangle{x + iw - bw, y, bw, bh}, u * 0.6f, inR(Rectangle{x + iw - bw, y, bw, bh}) ? t.accent : al(t.accent, 225));
        labelC("Save", x + iw - bw / 2, y, bh, ST_BOLD, A.uiPx, t.bg);
        if (inR(Rectangle{x + iw - bw, y, bw, bh})) { A.hand = true; if (A.click) { A.click = false; commitEdit(); return; } }
        if (btnO(Rectangle{x + iw - bw * 2 - u * 0.5f, y, bw, bh}, "Cancel")) { closeEdit(); return; }
        label("Tab next field  \xC2\xB7  Enter save  \xC2\xB7  Esc cancel", x, y, bh, 0, (int)(u * 0.82f), t.dim);
    }
}

// ---------------------------------------------------------------- settings panel
void panelSettings() {
    const Theme& t = TH();
    float u = A.uiPx, pad = u * 1.2f, bh = u * 2.3f, fh = u * 2.6f, lh = u * 1.4f;
    float pw = std::min(u * 34, (float)A.W - u * 2), iw = pw - pad * 2;
    float cp = u * 0.9f, ciw = iw - cp * 2;                       // card padding, inner width
    float cTop = u * 0.5f, titleH = u * 1.9f, cBot = u * 0.9f, gap = u * 0.9f;
    int sp = (int)(u * 0.82f);
    Color red{200, 70, 60, 255};

    auto booksHint = wrapText("New .epub files here are added automatically: at start, when you go Home and when this window regains focus.", ciw, 0, sp, 3);
    auto themeHint = wrapText("One text file per theme. Add or edit a .theme file, then press Reload.", ciw, 0, sp, 2);
    auto fontHint = wrapText("Used when a book names a font it does not contain. Add .ttf, .otf or .ttc files; aliases.txt maps a missing name to another.", ciw, 0, sp, 3);
    auto logHint = wrapText("Problems with books and files, with time stamps. Detailed logging adds every step; it is off by default. No book text is logged and your home folder shows as ~.", ciw, 0, sp, 3);
    auto resetHint = wrapText("Removes every book, category, tag, series, reading position and bookmark from epubr. Your .epub files are not deleted.", ciw, 0, sp, 3);
    size_t nerr = std::min<size_t>(themeErrors.size(), 3);
    std::string tdir = themesDir(), fdir = fontsDir();
    size_t nThemes = THEMES.size(), nFonts = fontlib::packedFontCount();

    // card heights, so the panel can be sized before anything is drawn
    float hBooks = cTop + titleH + fh + u * 0.5f + bh + u * 0.6f + booksHint.size() * lh + u * 0.4f + bh + cBot;
    auto hFolder = [&](size_t hint, size_t errs) { return cTop + titleH + lh + lh + u * 0.5f + bh + u * 0.6f + hint * lh + errs * lh + cBot; };
    float hThemes = hFolder(themeHint.size(), nerr), hFonts = hFolder(fontHint.size(), 0), hLog = hFolder(logHint.size(), 0) + u * 0.4f + bh;
    float hDanger = cTop + titleH + bh + u * 0.6f + resetHint.size() * lh + cBot;
    float h = pad + hBooks + gap + hThemes + gap + hFonts + gap + hLog + gap + hDanger + pad;

    Rectangle r = beginPanel(P_SET, pw, h);
    float y = r.y + pad - A.pScroll;

    auto card = [&](float ch, bool danger) {   // returns the inner left edge; draws the card background
        Rectangle c{r.x + pad, y, iw, ch};
        rr(c, u * 0.7f, danger ? al(red, 10) : al(t.fg, 9));
        rrl(c, u * 0.7f, std::max(1.0f, A.dpi), danger ? al(red, 110) : al(t.dim, 55));
        return c.x + cp;
    };
    auto title = [&](const char* s, float x, Color col) { label(s, x, y + cTop, titleH, ST_BOLD, (int)(u * 0.82f), col); };
    auto plural = [](size_t n, const char* one, const char* many) { return std::to_string(n) + " " + (n == 1 ? one : many); };
    // a folder card: what is loaded, where it lives, Open / Reload, one short hint, then any problems in red
    auto folderCard = [&](const char* name, const std::string& count, const std::string& dir, const char* openLabel, const char* reloadLabel,
                          const std::vector<std::string>& hint, size_t errs, const std::function<void()>& open, const std::function<void()>& reload, float ch,
                          const std::function<void(float, float)>& extra = nullptr) {
        float x = card(ch, false);
        title(name, x, t.dim);
        float yy = y + cTop + titleH;
        label(count, x, yy, lh, ST_BOLD, A.uiPx, t.fg);
        yy += lh;
        label(fitTail(dir.empty() ? "(no settings folder)" : elog::scrub(dir), ciw, 0, sp), x, yy, lh, 0, sp, t.dim);
        yy += lh + u * 0.5f;
        float g = u * 0.5f, w2 = (ciw - g) / 2;
        if (btnO(Rectangle{x, yy, w2, bh}, openLabel)) defer(open);
        if (btnO(Rectangle{x + w2 + g, yy, w2, bh}, reloadLabel)) defer(reload);
        yy += bh + u * 0.6f;
        for (auto& l : hint) { label(l, x, yy, lh, 0, sp, t.dim); yy += lh; }
        for (size_t i = 0; i < errs; ++i) { label(fit(themeErrors[i], ciw, 0, sp), x, yy, lh, 0, sp, red); yy += lh; }
        if (extra) extra(x, yy + u * 0.4f);
        y += ch + gap;
    };

    // ---- books folder
    {
        float x = card(hBooks, false);
        title("BOOKS FOLDER", x, t.dim);
        float yy = y + cTop + titleH;
        field(Rectangle{x, yy, ciw, fh}, A.setPath, 6, "Folder path, e.g. D:\\Books or ~/Library");
        yy += fh + u * 0.5f;
        float g = u * 0.5f, w3 = (ciw - g * 2) / 3;
        bool changed = A.setPath != booksDirectory();
        if (btnO(Rectangle{x, yy, w3, bh}, "Browse...")) defer([] { browseBooksPath(); });
        if (btnO(Rectangle{x + w3 + g, yy, w3, bh}, "Use default")) defer([] { A.booksDirSetting.clear(); A.setPath = booksDirectory(); saveState(); autoScan(); toast("Using the default Books folder"); });
        Rectangle ap{x + (w3 + g) * 2, yy, w3, bh};
        bool hv = changed && inR(ap);
        if (changed) {   // only offered once the path was edited
            rr(ap, u * 0.6f, hv ? t.accent : al(t.accent, 225));
            labelC("Apply", ap.x + ap.width / 2, ap.y, ap.height, ST_BOLD, A.uiPx, t.bg);
            if (hv) { A.hand = true; if (A.click) { A.click = false; defer([] { applyBooksPath(); }); } }
        }
        yy += bh + u * 0.6f;
        for (auto& l : booksHint) { label(l, x, yy, lh, 0, sp, t.dim); yy += lh; }
        yy += u * 0.4f;
        label("Include subfolders", x, yy, bh, 0, A.uiPx, t.fg);
        if (toggle(Rectangle{x, yy, ciw, bh}, A.scanSub)) defer([] { A.scanSub = !A.scanSub; saveState(); autoScan(); });
        y += hBooks + gap;
    }

    folderCard("THEMES", plural(nThemes, "theme", "themes") + " available", tdir, "Open folder", "Reload themes", themeHint, nerr,
               [] { openThemesFolder(); },
               [] { loadThemes(); toast(themeErrors.empty() ? "Themes reloaded" : "Themes reloaded, with problems"); A.dirty = true; }, hThemes);
    folderCard("FONTS", plural(nFonts, "font file", "font files") + " in epubr's font folders", fdir, "Open folder", "Reload fonts", fontHint, 0,
               [] { openFontsFolder(); },
               [] { loadFontFolders(); fontlib::rescanSystem(); refontBook(); toast("Fonts reloaded"); A.dirty = true; }, hFonts);
    folderCard("DIAGNOSTICS", "Log file", elog::path(), "Open log", "Clear log", logHint, 0,
               [] {
                   std::string lp = elog::path(), err;
                   if (lp.empty()) { toast("No settings folder available"); return; }
                   if (!pu::exists(lp)) elog::info("Log opened (it was empty)");
                   if (!openUrl(lp, err)) toast(err.empty() ? "Could not open the log" : err);
               },
               [] { elog::clear(); toast("Log cleared"); }, hLog,
               [&](float x, float yy) {
                   label("Detailed logging", x, yy, bh, 0, A.uiPx, t.fg);
                   if (toggle(Rectangle{x, yy, ciw, bh}, A.debugLog)) defer([] { A.debugLog = !A.debugLog; elog::setDebug(A.debugLog); elog::info(std::string("Detailed logging ") + (A.debugLog ? "on" : "off")); saveState(); });
               });

    // ---- danger zone, last and apart from the routine settings
    {
        float x = card(hDanger, true);
        title("DANGER ZONE", x, red);
        float yy = y + cTop + titleH;
        Rectangle b{x, yy, ciw, bh};
        bool hv = inR(b);
        if (hv) { A.hand = true; rr(b, u * 0.6f, al(red, 28)); }
        rrl(b, u * 0.6f, std::max(1.0f, A.dpi), al(red, 170));
        labelC("Reset library...", b.x + b.width / 2, b.y, b.height, 0, A.uiPx, red);
        if (hv && A.click) { A.click = false; defer([] { closePanel(); A.resetOn = true; A.dirty = true; }); }
        yy += bh + u * 0.6f;
        for (auto& l : resetHint) { label(l, x, yy, lh, 0, sp, t.dim); yy += lh; }
        y += hDanger;
    }
    endPanel(r, y);
}

// ---------------------------------------------------------------- render
// ---- home screen scrolling: wheel, keys and the middle button all move hTarget; the frame loop eases hScroll to it
float homeMax() { return std::max(0.0f, A.hContentH - A.H); }
void homeScrollBy(float d) {
    A.hTarget = std::clamp(A.hTarget + d, 0.0f, homeMax());
    if (!A.smooth) A.hScroll = A.hTarget;
    A.dirty = true;
}

// Marker drawn where the middle button was pressed: a ring with arrows; the arrow on the side being scrolled lights up.
void drawMidMarker() {
    if (!A.midScroll) return;
    const Theme& t = TH();
    float u = A.uiPx, r = u * 1.5f, cx = A.midOrigin.x, cy = A.midOrigin.y;
    float dy = A.mouse.y - cy, dead = u * 0.8f;
    bool up = dy < -dead, dn = dy > dead;
    DrawCircleV(Vector2{cx, cy}, r, al(t.panel, 240));
    DrawCircleLines((int)cx, (int)cy, r, al(t.dim, 170));
    DrawCircleV(Vector2{cx, cy}, std::max(2.0f, u * 0.22f), al(t.dim, 200));
    tri(cx, cy - r * 0.55f, u * 0.42f, 0, up ? t.accent : al(t.dim, 190));
    tri(cx, cy + r * 0.55f, u * 0.42f, 2, dn ? t.accent : al(t.dim, 190));
}

void render() {
    const Theme& t = TH();
    A.hand = false;
    BeginDrawing();
    ClearBackground(t.bg);
    A.frame++;
    A.focusSet = false;
    bool ctxClick = A.ctxOn && A.click;   // a click while the right-click menu is open belongs to the menu alone
    if (ctxClick) A.click = false;
    if (A.book) drawContent();
    UiFamily ui;
    A.block = A.modalOn();
    if (A.book) drawFooter();
    else if (A.saved.empty()) drawEmpty();
    else { A.block = A.modalOn() || A.panel != P_NONE; drawHome(); A.block = A.modalOn(); }
    drawChip();
    if (A.panel == P_TOC && A.book) drawToc();
    drawBar();
    switch (A.panel) {
        case P_VIEW: panelView(); break;
        case P_TEXT: panelText(); break;
        case P_GOTO: if (A.book) panelGoto(); break;
        case P_FIND: if (A.book) panelFind(); break;
        case P_LIB: panelLib(); break;
        case P_INFO: if (A.book) panelInfo(); break;
        case P_HELP: panelHelp(); break;
        case P_SET: panelSettings(); break;
        default: break;
    }
    A.block = A.ctxOn;
    drawModal();
    A.block = false;
    if (ctxClick) A.click = true;
    drawCtxMenu();
    if (A.pressed && !A.focusSet && !A.editOn) A.focus = 0;  // click elsewhere leaves a text field
    drawToast();
    A.fonts.flush();
    drawMidMarker();
    if (!A.shotPath.empty()) {  // dev: export one frame and quit
        Image im = LoadImageFromScreen();
        ExportImage(im, A.shotPath.c_str());
        UnloadImage(im);
        A.running = false;
    }
    EndDrawing();
    A.click = false;
    A.pressed = false;
    A.rclick = false;
    A.clickRepeat = false;
}

// ---------------------------------------------------------------- input
void onKey(int c) {
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (c == KEY_F11 || (c == KEY_ENTER && alt)) { ToggleBorderlessWindowed(); A.full = !A.full; relayout(-1); A.dirty = true; return; }

    if (A.resetOn) {  // destructive: needs a click, Enter does nothing
        if (c == KEY_ESCAPE) { A.resetOn = false; A.dirty = true; }
        return;
    }
    if (A.linkOn) {
        if (c == KEY_ESCAPE) { A.linkOn = false; A.dirty = true; }
        else if (c == KEY_ENTER || c == KEY_KP_ENTER) openLinkNow();
        return;
    }
    if (A.ctxOn) { if (c == KEY_ESCAPE) ctxClose(); return; }   // the right-click menu takes the keyboard until it closes
    if (A.focus) {  // typing into a Home / Organize / Settings text field
        switch (c) {
            case KEY_ESCAPE: if (A.editOn) closeEdit(); else { A.focus = 0; A.dirty = true; } return;
            case KEY_ENTER: case KEY_KP_ENTER: if (A.editOn) commitEdit(); else if (A.focus == 6) { A.focus = 0; applyBooksPath(); } else { A.focus = 0; A.dirty = true; } return;
            case KEY_TAB:
                if (A.editOn) {
                    A.focus = 2 + ((A.focus - 2 + (shift ? 3 : 1)) % 4);
                    if (std::string* ns = focusStr()) { edSync(A.focus, *ns); textedit::selectAll(A.fieldEd.st, *ns); }   // Tab selects what is in the next box
                    A.dirty = true;
                }
                return;
            default: break;
        }
        editorKey(A.focus, c, ctrl && !alt, shift);
        return;
    }
    if (A.menuOn) { if (c == KEY_ESCAPE) closeMenu(); return; }

    if (A.panel == P_FIND) {
        switch (c) {
            case KEY_ESCAPE: closePanel(); return;
            case KEY_ENTER: case KEY_KP_ENTER: stepMatch(shift ? -1 : 1); return;
            case KEY_DOWN: stepMatch(1); return;
            case KEY_UP: stepMatch(-1); return;
            case KEY_D: if (ctrl && !alt) { searchSelection(); return; } break;
            case KEY_C: if (ctrl && !A.findEd.st.hasSel()) { copySel(); return; } break;   // nothing selected in the box: copy the book's selection, as before
            default: break;
        }
        editorKey(7, c, ctrl && !alt, shift);
        return;
    }

    if (ctrl) {
        switch (c) {
            case KEY_C: copySel(); break;
            case KEY_D: if (A.book) searchSelection(); break;
            case KEY_A: if (A.book) selectAll(); break;
            case KEY_F: if (A.book) openPanel(P_FIND); else { A.focus = 1; A.dirty = true; } break;
            case KEY_O: defer([] { openDialog(); }); break;
            case KEY_B: addMark(); break;
            case KEY_COMMA: togglePanel(P_SET); break;
            case KEY_EQUAL: case KEY_KP_ADD: changeSize(A.fontPt + 1); break;
            case KEY_MINUS: case KEY_KP_SUBTRACT: changeSize(A.fontPt - 1); break;
            case KEY_ZERO: case KEY_KP_0: changeSize(20); break;
            default: break;
        }
        return;
    }

    if (c == KEY_ESCAPE) {
        if (A.panel != P_NONE) closePanel();
        else if (A.selActive) clearSel();
        else if (A.full) { ToggleBorderlessWindowed(); A.full = false; relayout(-1); }
        else if (A.book) defer([] { goHome(); autoScan(); });
        else if (!A.hsQuery.empty()) { A.hsQuery.clear(); A.dirty = true; }
        else A.running = false;  // already Home: quit
        return;
    }
    if (c == KEY_Q) { A.running = false; return; }
    if (c == KEY_F1 || (c == KEY_SLASH && shift) || c == KEY_H) { togglePanel(P_HELP); return; }
    if (c == KEY_D) { A.theme = (A.theme + 1) % (int)THEMES.size(); A.dirty = true; saveState(); return; }
    if (c == KEY_F) { if (A.fonts.toggleFamily()) { relayout(-1); saveState(); } return; }
    if (c == KEY_EQUAL || c == KEY_KP_ADD) { changeSize(A.fontPt + 1); return; }
    if (c == KEY_MINUS || c == KEY_KP_SUBTRACT) { changeSize(A.fontPt - 1); return; }
    if (c == KEY_ZERO || c == KEY_KP_0) { changeSize(20); return; }
    if (c == KEY_W) {
        A.dualMode = (A.dualMode + 1) % 3;
        relayout(-1);
        saveState();
        const char* nm[3] = {"One page", "Two pages", "Two pages in fullscreen"};
        std::string msg = nm[A.dualMode];
        if (A.dualMode != 0 && A.W < A.bodyPx * 36) msg += " (window too narrow)";
        toast(msg);
        return;
    }
    if (c == KEY_M) { A.pinBar = !A.pinBar; A.dirty = true; saveState(); return; }
    if (c == KEY_L) { togglePanel(P_LIB); return; }
    if (c == KEY_V) { togglePanel(P_VIEW); return; }
    if (c == KEY_S) { togglePanel(P_TEXT); return; }
    if (!A.book) {  // Home screen keys
        float page = A.H * 0.8f, u = A.uiPx;
        auto sc = [&](float d) { homeScrollBy(d); };
        if (c == KEY_SLASH) { A.focus = 1; A.swallowSlash = true; A.dirty = true; }
        else if (c == KEY_DOWN || c == KEY_J) sc(u * 4);
        else if (c == KEY_UP || c == KEY_K) sc(-u * 4);
        else if (c == KEY_PAGE_DOWN || c == KEY_SPACE) sc(shift ? -page : page);
        else if (c == KEY_PAGE_UP) sc(-page);
        else if (c == KEY_HOME) sc(-1e9f);
        else if (c == KEY_END) sc(1e9f);
        return;
    }
    if (A.panel == P_NONE && !A.keyRepeat && (c == KEY_BACKSPACE || (alt && c == KEY_LEFT))) { goBack(); return; }
    if (c == KEY_I) { togglePanel(P_INFO); return; }
    if (c == KEY_G) { togglePanel(P_GOTO); return; }
    if (c == KEY_B) { addMark(); return; }
    if (c == KEY_SLASH) { openPanel(P_FIND); return; }

    if (A.panel == P_TOC) {
        int n = (int)A.book->toc.size();
        int page = std::max(1, (int)((A.H - barH() - tocHead()) / tocRow()) - 1);
        switch (c) {
            case KEY_T: case KEY_TAB: closePanel(); break;
            case KEY_UP: case KEY_K: A.tocSel = std::max(0, A.tocSel - 1); break;
            case KEY_DOWN: case KEY_J: A.tocSel = std::min(n - 1, A.tocSel + 1); break;
            case KEY_PAGE_UP: A.tocSel = std::max(0, A.tocSel - page); break;
            case KEY_PAGE_DOWN: A.tocSel = std::min(n - 1, A.tocSel + page); break;
            case KEY_HOME: A.tocSel = 0; break;
            case KEY_END: A.tocSel = n - 1; break;
            case KEY_ENTER: case KEY_KP_ENTER: {
                auto& e = A.book->toc[A.tocSel];
                closePanel();
                openChapter(e.spine, 0, e.frag);
                saveState();
                return;
            }
            default: return;
        }
        if (A.panel == P_TOC) tocEnsureVisible();
        A.dirty = true;
        return;
    }

    switch (c) {
        case KEY_T: case KEY_TAB: openPanel(P_TOC); break;
        case KEY_SPACE: shift ? pageUp() : pageDown(); break;
        case KEY_PAGE_DOWN: case KEY_RIGHT: pageDown(); break;
        case KEY_PAGE_UP: case KEY_LEFT: pageUp(); break;
        case KEY_DOWN: case KEY_J: scrollBy(A.bodyPx * 3.0f); break;
        case KEY_UP: case KEY_K: scrollBy(-A.bodyPx * 3.0f); break;
        case KEY_HOME: if (dualOn()) setLeft(0); else { A.target = 0; A.dirty = true; } break;
        case KEY_END: if (dualOn()) setLeft(((int)A.pageTops.size() - 1) & ~1); else { A.target = A.maxScroll; A.dirty = true; } break;
        case KEY_N: case KEY_RIGHT_BRACKET: gotoChapter(A.chap + 1); break;
        case KEY_P: case KEY_LEFT_BRACKET: gotoChapter(A.chap - 1); break;
        default: break;
    }
}

int tocRowAt(Vector2 m) {
    float top = barH() + tocHead();
    if (m.x > tocPanelW() || m.y < top) return -1;
    int i = (int)((m.y - top + A.tocScroll) / tocRow());
    return i >= 0 && i < (int)A.book->toc.size() ? i : -1;
}

void startSelection(Vector2 m, double now) {
    bool dbl = now - A.lastClickT < 0.35 && std::fabs(m.x - A.lastClickP.x) < 6 && std::fabs(m.y - A.lastClickP.y) < 6;
    A.lastClickT = dbl ? -10 : now;
    A.lastClickP = m;
    A.chipScroll = -1;
    if (dbl) {
        Pos s = hitPos(m, 0);
        if (valid(s)) {
            wordAt(s, A.selA, A.selB);
            A.selActive = true;
            A.selecting = false;
            A.chipScroll = A.scroll;
            A.chipPos = m;
            A.dirty = true;
            return;
        }
    }
    Pos p = hitPos(m, 2);
    if (!valid(p)) { clearSel(); return; }
    A.selA = A.selB = p;
    A.selActive = false;
    A.selecting = true;
    A.dirty = true;
}

void onMouse(double now) {
    Vector2 m = GetMousePosition(), d = GetMouseDelta();
    A.mouse = m;
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT),
         released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    A.mouseDown = down;
    if (A.holdOn) {  // holding a panel button: fire it again and again
        if (!down || A.panel == P_NONE) A.holdOn = false;
        else if (CheckCollisionPointRec(m, A.holdR) && now >= A.holdNext) { A.click = true; A.clickRepeat = true; A.holdNext = now + 0.07; A.dirty = true; }
    }
    bool moved = d.x != 0 || d.y != 0;
    if (moved && (A.panel != P_NONE || A.barT > 0.01f || down || A.chipScroll >= 0 || !A.book || A.ctxOn)) A.dirty = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        if (A.ctxOn) ctxClose();   // a right-click elsewhere closes the menu and may open the next one
        A.rclick = true;
        A.dirty = true;
        if (A.book && A.panel == P_NONE && !A.modalOn() && m.y < A.viewH && !(A.barT > 0.5f && m.y < barH())) openReaderMenu(m);
    }
    A.pressed = pressed;
    float u = A.uiPx;
    if (!A.book && IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) && !A.modalOn() && A.hContentH > A.H + 1 && m.y > barH() &&
        (A.panel == P_NONE || !CheckCollisionPointRec(m, A.pRect))) {  // hold the middle button on the home screen: scroll by dragging
        A.midScroll = true;
        A.midOrigin = m;
        A.hTarget = A.hScroll;
        A.dirty = true;
    }
    bool onBar = A.barT > 0.5f && m.y < barH();

    Vector2 wheel = GetMouseWheelMoveV();
    if (wheel.y != 0 && A.ctxOn) ctxClose();
    if (wheel.y != 0 && !A.linkOn && !A.resetOn) {
        if (A.panel == P_TOC && A.book && m.x < tocPanelW()) { A.tocScroll -= wheel.y * u * 3; tocClamp(); A.dirty = true; }
        else if (A.panel != P_NONE && A.panel != P_TOC && CheckCollisionPointRec(m, A.pRect)) {
            A.pScroll = std::clamp(A.pScroll - wheel.y * u * 2.5f, 0.0f, std::max(0.0f, A.pContentH - A.pRect.height));
            A.dirty = true;
        } else if (!A.book) {
            if (!A.modalOn() && !A.midScroll) homeScrollBy(-wheel.y * u * 5);
        } else if (A.panel != P_HELP) {
            if (dualOn()) { A.wheelAcc += -wheel.y; if (std::fabs(A.wheelAcc) >= 1.0f) { scrollBy(A.wheelAcc); A.wheelAcc = 0; } }
            else scrollBy(-wheel.y * A.bodyPx * 3.0f);
        }
    }

    if (pressed) {
        A.pressLink = -1;
        if (A.linkOn || A.resetOn || A.ctxOn) { A.click = true; A.dirty = true; }
        else if (onBar) { A.click = true; A.dirty = true; }
        else if (A.panel == P_TOC && A.book) {
            if (m.x > tocPanelW()) closePanel();
            else { int i = tocRowAt(m); if (i >= 0) { auto e = A.book->toc[i]; closePanel(); openChapter(e.spine, 0, e.frag); saveState(); } }
        } else if (A.panel != P_NONE) {
            if (CheckCollisionPointRec(m, A.pRect)) { A.click = true; A.dirty = true; }
            else closePanel();
        } else if (!A.book) { A.click = true; A.dirty = true; }
        else if (A.chipScroll == A.scroll && A.selActive && CheckCollisionPointRec(m, A.chipR)) { copySel(); clearSel(); }
        else if (m.y >= A.viewH) { A.seeking = true; seekBook(m.x / A.W); }
        else { A.pressLink = linkAt(m); A.pressPos = m; startSelection(m, now); }
    }
    if (!A.book && A.panel != P_NONE && pressed && !onBar && CheckCollisionPointRec(m, A.pRect)) { A.click = true; }

    if (down && moved) {
        if (A.seeking && A.book) seekBook(m.x / A.W);
        if (A.selecting) {
            Pos p = hitPos(m, 2);
            if (valid(p) && !(p == A.selB)) { A.selB = p; A.selActive = !(A.selA == A.selB); A.dirty = true; }
        }
    }
    if (A.panel == P_TOC && A.book && moved) {
        int i = tocRowAt(m);
        if (i >= 0 && i != A.tocSel) { A.tocSel = i; A.dirty = true; }
    }
    if (released) {
        A.fDrag = 0;
        if (A.pressLink >= 0) {  // a click, not a drag: follow the link
            int l = A.pressLink;
            A.pressLink = -1;
            if (!A.selActive && !A.linkOn && std::fabs(m.x - A.pressPos.x) < 6 && std::fabs(m.y - A.pressPos.y) < 6) defer([l] { followLink(l); });
        }
        if (A.active) A.dirty = true;
        A.active = 0;
        A.seeking = false;
        if (A.selecting) {
            A.selecting = false;
            if (A.selActive) { A.chipScroll = A.scroll; A.chipPos = m; }
            else clearSel();
            A.dirty = true;
        }
    }
    if (moved) {
        bool live = A.book && A.panel == P_NONE && !onBar && !A.linkOn && !A.resetOn && m.y < A.viewH;
        bool ot = live && valid(hitPos(m, 0));
        int ol = live ? linkAt(m) : -1;
        if (ot != A.overText || ol != A.overLink) A.dirty = true;  // cursor changes show on the next frame
        A.overText = ot;
        A.overLink = ol;
    }
}

}  // namespace

// raylib warnings and errors (failed image loads, file errors...) go to the epubr log too
void raylibLog(int level, const char* text, va_list args) {
    if (level < LOG_WARNING) return;
    char buf[1024];
    vsnprintf(buf, sizeof buf, text, args);
    elog::write(level >= LOG_ERROR ? "ERROR" : "WARN ", std::string("raylib: ") + buf);
}

int main(int argc0, char** argv0) {
    elog::init(configDir());
    bool argsWide = false;
    std::vector<std::string> argStore = pu::commandLineArgs(argc0, argv0, &argsWide);
    std::vector<char*> argPtrs;
    for (auto& a : argStore) argPtrs.push_back(&a[0]);
    argPtrs.push_back(nullptr);
    int argc = (int)argStore.size();
    char** argv = argPtrs.data();
    elog::installCrashReport();
    std::set_terminate([] {
        std::string what = "unknown";
        try { if (auto p = std::current_exception()) std::rethrow_exception(p); } catch (const std::exception& e) { what = e.what(); } catch (...) {}
        elog::error("Unhandled exception, epubr is closing: " + what + " | last steps: " + elog::crumbs());
        std::abort();
    });
    std::string file, shotPanel, shotFind;
    int shotChap = -1, shotTheme = -1, shotDim = -1;
    std::string shotVal;
    bool shotEdit = false, shotMenu = false;
    std::string importDir, devRestore, devBackup;
    bool shotBar = false, shotSelect = false, shotDual = false, shotFull = false, debugArg = false;
    int shotW = 0, shotH = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--shot" && i + 1 < argc) A.shotPath = argv[++i];           // dev: render one frame to image, exit
        else if (a == "--chapter" && i + 1 < argc) shotChap = atoi(argv[++i]);
        else if (a == "--theme" && i + 1 < argc) shotTheme = atoi(argv[++i]);
        else if (a == "--panel" && i + 1 < argc) shotPanel = argv[++i];
        else if (a == "--find" && i + 1 < argc) shotFind = argv[++i];
        else if (a == "--bar") shotBar = true;
        else if (a == "--debug") debugArg = true;
        else if (a == "--select") shotSelect = true;
        else if (a == "--dual") shotDual = true;
        else if (a == "--fullscreen") shotFull = true;
        else if (a == "--dim" && i + 1 < argc) shotDim = atoi(argv[++i]);
        else if (a == "--val" && i + 1 < argc) shotVal = argv[++i];
        else if (a == "--edit") shotEdit = true;
        else if (a == "--import" && i + 1 < argc) importDir = argv[++i];
        else if (a == "--restore" && i + 1 < argc) devRestore = argv[++i];
        else if (a == "--backup" && i + 1 < argc) devBackup = argv[++i];
        else if (a == "--menu") shotMenu = true;
        else if (a == "--w" && i + 1 < argc) shotW = atoi(argv[++i]);
        else if (a == "--h" && i + 1 < argc) shotH = atoi(argv[++i]);
        else if (a == "-h" || a == "--help") { printf("usage: epubr [book.epub]\n"); return 0; }
        else file = a;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetTraceLogCallback(raylibLog);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(shotW > 0 ? shotW : 900, shotH > 0 ? shotH : 1000, "epubr");
    SetExitKey(KEY_NULL);
    SetWindowMinSize(640, 400);
    {
        Image ic = loadPicture(ICON_PNG, sizeof ICON_PNG, nullptr);
        if (ic.data) {
            SetWindowIcon(ic);
            A.logo = LoadTextureFromImage(ic);
            if (A.logo.id) SetTextureFilter(A.logo, TEXTURE_FILTER_BILINEAR);
            UnloadImage(ic);
        }
    }

    std::string err;
    if (!A.fonts.init(err)) {
        fprintf(stderr, "epubr: %s\n", err.c_str());
        CloseWindow();
        return 1;
    }
    loadThemes();
    loadFontFolders();
    loadState();
    if (debugArg || !pu::getenvUtf8("EPUBR_DEBUG").empty()) { A.debugLog = true; elog::setDebug(true); }
    if (argsWide) elog::debug("Command line read as wide characters (UTF-8 arguments)");
    elog::info("epubr started | " +
#ifdef _WIN32
               std::string("Windows, ANSI code page ") + std::to_string(pu::acpCodePage()) +
#else
               std::string("Linux/Unix") +
#endif
               " | library: " + std::to_string(A.saved.size()) + " book(s) | Books folder: " + booksDirectory() +
               (A.scanSub ? " (with subfolders)" : " (no subfolders)"));
    startMissScan();
    autoScan();
    if (!A.shotPath.empty()) { while (!A.importQ.empty()) pumpImport(); startMissScan(); for (int guard = 0; (A.hashScan || A.pagesScan) && guard < 100000; ++guard) { pumpHashScan(); pumpPagesScan(); } }  // dev: finish the background passes
    if (shotTheme >= 0) A.theme = shotTheme;
    if (shotDual) A.dualMode = 1;
    if (shotFull) { A.full = true; A.dualMode = 2; }
    if (shotDim >= 0) A.hDim = shotDim;
    if (!shotVal.empty()) A.hVal = shotVal;
    if (A.shotPath.empty()) covers::start(2);   // cover pictures are prepared on two background threads (the dev screenshot builds them inline)
    metrics();
    if (!file.empty()) openBook(file);
    if (!devBackup.empty()) exportBackupTo(devBackup);
    if (!devRestore.empty()) restoreBackupFrom(devRestore);
    if (!importDir.empty()) { addFolder(importDir); while (!A.importQ.empty()) pumpImport(); if (!A.shotPath.empty()) { startMissScan(); for (int guard = 0; (A.hashScan || A.pagesScan) && guard < 100000; ++guard) { pumpHashScan(); pumpPagesScan(); } } }
    bool shot = !A.shotPath.empty();
    if (shot && !A.book && !A.saved.empty()) {
        if (shotEdit) openEdit(A.saved[0].path);
        if (shotMenu) openMenuFor(A.saved[0].path, Vector2{300, 260});
    }
    if (shot && shotChap >= 0 && A.book) openChapter(shotChap);
    if (shot) {
        if (shotBar) A.pinBar = true;
        if (!shotFind.empty()) A.findQ = shotFind;
        if (shotSelect && A.book && A.lay.words.size() > 40) {
            A.selA = Pos{4, 0}; A.selB = Pos{26, 3}; A.selActive = true; A.chipScroll = A.scroll;
            A.chipPos = Vector2{A.left + A.colW * 0.5f, 300};
        }
        static const char* NAMES[] = {"", "toc", "goto", "find", "view", "text", "lib", "info", "help", "settings"};
        for (int p = 1; p < P_COUNT; ++p) if (shotPanel == NAMES[p]) {
            A.barT = 1;
            // anchor positions come from the first bar draw; render once off-screen to fill them
            A.anchor[p] = A.W * (p == P_VIEW || p == P_TEXT || p == P_INFO || p == P_SET ? 0.75f : 0.2f);
            openPanel((Panel)p);
        }
        if (A.pinBar || !A.book) A.barT = 1;
    }

    double last = GetTime();
    int lastBlink = -1;
    bool hadFocus = true;
    while (A.running && !WindowShouldClose()) {
        double now = GetTime(), dt = std::min(now - last, 0.1);
        last = now;
        if (IsFileDropped()) {
            FilePathList f = LoadDroppedFiles();
            if (f.count == 1 && !pu::isDir(f.paths[0])) openBook(f.paths[0]);
            else for (unsigned i = 0; i < f.count; ++i) {
                if (pu::isDir(f.paths[i])) addFolder(f.paths[i]);
                else if (pu::hasEpubExt(f.paths[i])) A.importQ.push_back(f.paths[i]);
            }
            UnloadDroppedFiles(f);
        }
        if (GetScreenWidth() != A.W || GetScreenHeight() != A.H) relayout(-1);
        else if ((A.frame & 15) == 0 && std::fabs(std::clamp(windowScale(), 1.0f, 4.0f) - A.dpi) > 0.01f) relayout(-1);   // dragged to a monitor with another scale

        int k;
        while ((k = GetKeyPressed()) != 0) onKey(k);
        {  // held keys repeat: page keys ~11/s, scroll keys ~33/s, after a 0.4s delay
            struct Rep { int key; double every; bool down; double next; };
            static Rep REP[] = {{KEY_SPACE, 0.09, false, 0}, {KEY_PAGE_DOWN, 0.09, false, 0}, {KEY_PAGE_UP, 0.09, false, 0},
                                {KEY_RIGHT, 0.09, false, 0}, {KEY_LEFT, 0.09, false, 0}, {KEY_DOWN, 0.03, false, 0},
                                {KEY_UP, 0.03, false, 0}, {KEY_J, 0.03, false, 0}, {KEY_K, 0.03, false, 0},
                                {KEY_BACKSPACE, 0.04, false, 0}, {KEY_DELETE, 0.04, false, 0}};
            for (auto& r : REP) {
                if (!IsKeyDown(r.key)) { r.down = false; continue; }
                if (!r.down) { r.down = true; r.next = now + 0.4; continue; }
                if (now >= r.next) {
                    bool box = (r.key == KEY_LEFT || r.key == KEY_RIGHT) && (A.focus || A.panel == P_FIND);   // the caret moves faster than a page turns
                    r.next = now + (box ? 0.03 : r.every); A.keyRepeat = true; onKey(r.key); A.keyRepeat = false;
                }
            }
        }
        int ch;
        bool typed = false;
        while ((ch = GetCharPressed()) != 0) {
            if (A.ctxOn) continue;
            if (A.panel == P_FIND && ch >= 32) { if (edInsertChar(7, ch)) typed = true; }
            else if (A.swallowSlash && ch == '/') continue;
            else if (A.focus && ch >= 32) edInsertChar(A.focus, ch);
        }
        A.swallowSlash = false;
        if (typed) runFind(true);
        if (!shot) onMouse(now);
        if (!A.book) pumpImport();
        pumpMissScan();
        pumpHashScan();
        pumpPagesScan();
        pumpCovers();
        {  // new files in the Books folder: look again when the window comes back into focus
            bool f = IsWindowFocused();
            if (f && !hadFocus) { loadThemes(); if (fontlib::refreshPackedIfChanged()) refontBook(); A.dirty = true; startMissScan(); if (!A.book) autoScan(); }  // pick up edited theme files and new books
            hadFocus = f;
        }

        // drag-selection autoscroll
        if (A.selecting && A.mouseDown && !dualOn()) {
            float edge = A.uiPx * 2.0f, dy = 0;
            if (A.mouse.y < edge) dy = -A.bodyPx * 0.35f;
            else if (A.mouse.y > A.viewH - edge) dy = A.bodyPx * 0.35f;
            if (dy != 0) {
                A.scroll = A.target = std::clamp(A.scroll + dy, 0.0f, A.maxScroll);
                Pos p = hitPos(A.mouse, 2);
                if (valid(p)) { A.selB = p; A.selActive = !(A.selA == A.selB); }
                A.dirty = true;
            }
        }

        // top bar: shows on hover near the top edge, or while a panel is open
        bool hoverTop = !shot && IsCursorOnScreen() && !A.mouseDown && A.mouse.y >= 0 && A.mouse.y < barH() + (A.barT > 0.5f ? A.uiPx * 0.4f : 0);
        float want = (A.pinBar || A.panel != P_NONE || !A.book || hoverTop) ? 1.0f : 0.0f;
        if (std::fabs(A.barT - want) > 0.001f) {
            A.barT += (want - A.barT) * (float)(1.0 - std::exp(-dt * 18.0));
            if (std::fabs(A.barT - want) < 0.01f) A.barT = want;
            A.dirty = true;
        }

        // scrolling
        if (!A.smooth || dualOn()) {
            if (A.scroll != A.target) { A.scroll = A.target; A.dirty = true; }
        } else if (std::fabs(A.target - A.scroll) > 0.3f) {
            A.scroll += (A.target - A.scroll) * (float)(1.0 - std::exp(-dt * 22.0));
            if (std::fabs(A.target - A.scroll) <= 0.3f) A.scroll = A.target;
            A.dirty = true;
        }

        // home screen: middle-button scrolling (speed grows with the distance from where it was pressed), else easing
        if (!A.book) {
            float mx = homeMax();
            if (A.midScroll) {
                if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) || A.modalOn()) { A.midScroll = false; A.hTarget = A.hScroll; A.dirty = true; }
                else {
                    float d = A.mouse.y - A.midOrigin.y, dead = A.uiPx * 0.8f, ad = std::fabs(d);
                    if (ad > dead) {
                        float e = ad - dead, v = (d < 0 ? -1.0f : 1.0f) * e * (7.0f + e * 0.035f);   // px per second
                        float ns = std::clamp(A.hScroll + v * (float)dt, 0.0f, mx);
                        if (ns != A.hScroll) { A.hScroll = A.hTarget = ns; A.dirty = true; }
                    }
                }
            } else if (!A.smooth) {
                if (A.hScroll != A.hTarget) { A.hScroll = A.hTarget; A.dirty = true; }
            } else if (std::fabs(A.hTarget - A.hScroll) > 0.3f) {
                A.hScroll += (A.hTarget - A.hScroll) * (float)(1.0 - std::exp(-dt * 20.0));
                if (std::fabs(A.hTarget - A.hScroll) <= 0.3f) A.hScroll = A.hTarget;
                A.dirty = true;
            }
        } else if (A.midScroll) A.midScroll = false;

        // toast fade, caret blink
        if (A.toastUntil > 0) { A.dirty = true; if (now >= A.toastUntil) A.toastUntil = 0; }
        if (A.panel == P_FIND || A.focus) { int b = (int)(now * 2); if (b != lastBlink) { lastBlink = b; A.dirty = true; } }

        if (A.dirty) {
            A.dirty = false;
            double rt0 = GetTime();
            render();
            double rms = (GetTime() - rt0) * 1000;
            static double lastSlowLog = -10;
            if (rms > 50 && elog::debugOn() && now - lastSlowLog > 1.0) {   // with Detailed logging on, a frame that stalls says what was on screen
                lastSlowLog = now;
                int covers = 0;
                for (auto& kv : A.covers) if (kv.second.t.id) ++covers;
                elog::debug("Slow frame: " + std::to_string((int)rms) + " ms to draw and present | " + (A.book ? "reading chapter " + std::to_string(A.chap + 1) : std::string("library home")) +
                            " | panel=" + std::to_string((int)A.panel) + " window=" + std::to_string(A.W) + "x" + std::to_string(A.H) + " scale=" + std::to_string(A.dpi).substr(0, 4) +
                            " covers loaded=" + std::to_string(covers) + (A.coverPending ? " (more loading)" : "") + " dual=" + (dualOn() ? "yes" : "no"));
            }
            if (A.deferred) {
                auto f = std::move(A.deferred);
                A.deferred = nullptr;
                try { f(); }
                catch (const std::exception& ex) { elog::error(std::string("An action failed with an exception and was abandoned: ") + ex.what() + " | last steps: " + elog::crumbs()); toast("Something went wrong; details are in the log"); }
                catch (...) { elog::error("An action failed with an unknown exception and was abandoned | last steps: " + elog::crumbs()); toast("Something went wrong; details are in the log"); }
                A.dirty = true;
            }
            if (A.saveFlag) { A.saveFlag = false; saveState(); }
            int cur = MOUSE_CURSOR_DEFAULT;
            if (A.hand || A.overLink >= 0 || (A.book && A.mouse.y >= A.viewH && A.panel == P_NONE) ||
                (A.panel == P_TOC && A.book && tocRowAt(A.mouse) >= 0)) cur = MOUSE_CURSOR_POINTING_HAND;
            else if (A.overText) cur = MOUSE_CURSOR_IBEAM;
            if (A.midScroll) cur = MOUSE_CURSOR_RESIZE_NS;
            if (cur != A.cursor) { A.cursor = cur; SetMouseCursor(cur); }   // raylib allocates a new cursor object on every call
        } else { PollInputEvents(); WaitTime(0.008); }  // idle: ~0% CPU
    }
    saveState();
    if (A.book) { bookfonts::summarize(A.fonts); elog::info("epubr closing with \"" + A.book->title + "\" open at chapter " + std::to_string(A.chap + 1)); }
    else elog::info("epubr closing");
    covers::stop();
    clearImages();
    if (A.logo.id) UnloadTexture(A.logo);
    A.fonts.shutdown();
    CloseWindow();
    return 0;
}
