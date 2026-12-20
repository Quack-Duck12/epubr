// Shared state, types and declarations of the epubr application (host). The definitions live in
// host/app/*.cpp and host/ui/*.cpp, one file per area.
#pragma once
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
#include "modules.h"
#include "platform.h"
#include "textedit.h"
#include "pathutil.h"
#include "xml.h"

namespace app {

enum Panel { P_NONE, P_TOC, P_GOTO, P_FIND, P_VIEW, P_TEXT, P_LIB, P_INFO, P_HELP, P_SET, P_COUNT };

struct Theme { Color bg, fg, dim, accent, panel; std::string name; };
extern const Theme BUILTIN_THEMES[4];
extern std::vector<Theme> THEMES;
  extern const float COLEM[3];


struct Pos { int w = -1, c = 0; };bool valid(const Pos& p);
bool operator==(const Pos& a, const Pos& b);
bool operator<(const Pos& a, const Pos& b);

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
};
extern App A;
const Theme& TH();
Color al(Color c, int a);
void defer(std::function<void()> f);
void markSave();
float barH();
bool dualOn();
int pageIndexOf(float y);
void setLeft(int idx);


float progress();
float chapterFrac();
pages::Where bookWhere();
int curPage();
std::string chapterTitle();void toast(const std::string& s);
std::string configDir();
bool samePath(const std::string& a, const std::string& b);
Recent* findRecKey(const std::string& p);
bool isIgnored(const std::string& p);
void unignore(const std::string& p);
std::string baseName(const std::string& p);
std::string themesDir();
extern std::vector<std::string> themeErrors;
std::string thTrim(const std::string& s);
std::string thLower(std::string s);
Color mixColor(Color a, Color b, float t);
bool parseColor(const std::string& in, Color& out);
bool parseThemeFile(const std::filesystem::path& p, Theme& th, std::string& err, bool* hidden = nullptr);
void writeDefaultThemes(const std::filesystem::path& dir);
int themeIndex(const std::string& name);
std::vector<std::filesystem::path> themeFilesIn(const std::filesystem::path& dir);
void loadThemes();
std::string fontsDir();
void loadFontFolders();
std::string hexDecode(const std::string& in);
std::string iniUnescape(const std::string& in);

using Ini = std::map<std::string, std::map<std::string, std::string>>;Ini parseIni(const std::string& path);
std::string iniGet(const Ini& ini, const std::string& sec, const std::string& key, const std::string& def = "");
void loadLegacyState(const std::string& path);
bool loadIniState(const std::string& path);

void saveState();
int pageCount();std::string dbPath();
std::map<std::string, std::string> settingsMap();
std::string flatten(const std::map<std::string, std::string>& m);
void applySettings(const std::map<std::string, std::string>& m);
std::string recSig(const Recent& e);
std::string marksSigOf();
std::string ignSigOf();
void repairLoadedPaths();
std::tm localTm(time_t t);
void autoBackup();
std::string newestAutoBackup();
bool openLibraryDb(bool& fresh);
void loadFromDb();
void loadState();
void saveState();
const char* imageInfo(const std::string& d, int& w, int& h);
bool imgDims(const std::string& path, int& w, int& h);
Image loadPicture(const unsigned char* data, size_t size, std::string* why);
const Texture2D* imgTexture(const std::string& path);
void clearImages();
void clearSel();


void runFind(bool jump);void metrics();
void relayout(float frac);
void closePanel();
void openChapter(int idx, float frac = 0, const std::string& frag = "", bool end = false);
void gotoChapter(int idx, bool end = false);
bool openBookImpl(const std::string& argPath);
bool openBook(const std::string& argPath);
void openDialog();
std::string defaultBooksDirectory();
std::string booksDirectory();
std::string uniqueBookDestination(const std::string& source);
void putCurrentBookInBooks(bool moveFile);
void exportBackupTo(const std::string& dest);
void exportBackup();
void restoreBackupFrom(const std::string& src);
void restoreBackup();
std::string lc(std::string s);
std::string trim(const std::string& s);
void utf8Pop(std::string& s);
Recent* findRec(const std::string& p);
int statusOf(const Recent& e);
std::vector<std::string> splitTags(const std::string& t);
std::string joinTags(const std::vector<std::string>& v);
bool hasTag(const Recent& e, const std::string& tag);
std::vector<std::string> valuesOf(int dim);
std::vector<std::string> seriesParts(const std::string& s);
std::string seriesJoin(const std::vector<std::string>& v, size_t n);
bool seriesUnder(const std::string& series, const std::string& prefix);
int natCmp(const std::string& x, const std::string& y);
int cmpSeries(const std::string& a, const std::string& b);
bool matchesFilter(const Recent& e, const std::string& q);
void fixFilter();
std::string absPath(const std::string& p);
bool libFileExists(Recent& e);
void startHashScan();
void startMissScan();
void pumpPagesScan();
void pumpHashScan();
void pumpMissScan();
int countMissing();
void locateFile(const std::string& p);
void goHome();
void addFolder(const std::string& dir, bool quiet = false, bool recursive = true);
void folderDialog();
void pumpImport();
void autoScan();
void applyBooksPath();
void browseBooksPath();
void refontBook();
void openFontsFolder();
void openThemesFolder();
void resetLibrary();
void removeBook(const std::string& p);
void closeMenu();
void openMenuFor(const std::string& p, Vector2 at);
void openEdit(const std::string& p);
void closeEdit();
void commitEdit();
std::string* focusStr();
void scrollBy(float d);
void pageDown();
void pageUp();
int currentTocIndex();
std::string chapterTitle();
float chapterFrac();
pages::Where bookWhere();
float progress();
float pageStep();
int pageCount();
int curPage();
void goPage(int p);
void seekBook(float f);
float measureWord(const Word& w, size_t bytes);
float wordW(const Word& w);
float prefixW(const Word& w, int bytes);
void ensureMap();
int charAt(const Word& w, float rel);
Pos posInLine(const Line& ln, float dx);
bool screenToDoc(Vector2 m, float& dx, float& dy, bool nearest);
Pos hitPos(Vector2 m, int mode);
int linkAt(Vector2 m);
void goBack();
void followLink(int li);
void wordAt(Pos p, Pos& a, Pos& b);
void selectAll();
std::string selectedText();
void copySel();
Pos offToPos(size_t off, bool isEnd);
void showMatch(int i);
void runFind(bool jump);
void stepMatch(int dir);
void addMark();
int tocPanelW();
float tocHead();
float tocRow();
void tocEnsureVisible();
void tocClamp();
void openPanel(Panel p);
void togglePanel(Panel p);
void changeSize(int pt);
void fill(float x, float y, float w, float h, Color c);
float baselineIn(float y, float h, int style, int px);
void text(const std::string& s, float x, float baseline, int style, int px, Color c);
float textW(const std::string& s, int style, int px);
void label(const std::string& s, float x, float y, float h, int st, int px, Color c);
void labelR(const std::string& s, float right, float y, float h, int st, int px, Color c);
void labelC(const std::string& s, float cx, float y, float h, int st, int px, Color c);
std::string fit(const std::string& s, float maxW, int style, int px);
std::string fitTail(std::string t, float maxW, int style, int px);


struct UiFamily {  // draw UI in sans, restore reading family after
    int prev;
    UiFamily() { prev = A.fonts.rawFamily(); A.readFam = prev; A.fonts.rawFamily(1); }
    ~UiFamily() { A.fonts.rawFamily(prev); }
};std::string fmtBytes(long long b);
bool inR(Rectangle r);
bool btnBase(Rectangle r, const std::string& s, bool active, bool outline, int px, bool rep = false);
bool btn(Rectangle r, const std::string& s, bool active = false);
bool btnO(Rectangle r, const std::string& s);
bool btnOR(Rectangle r, const std::string& s);
void tri(float cx, float cy, float s, int dir, Color c);
bool iconBtn(Rectangle r, int dir);
int segmented(Rectangle r, const std::vector<std::string>& labels, int sel);
bool toggle(Rectangle row, bool on);
int stepper(float right, float y, float h, const std::string& val, float valW);
int arrowStepper(float right, float y, float h, const std::string& val, float valW);
bool slider(int id, float x, float y, float w, float& v);
void section(const std::string& s, float x, float y);
Rectangle beginPanel(Panel p, float w, float h);
void endPanel(const Rectangle& r, float yEnd);
void hiRange(const Line& ln, Pos a, Pos b, Color col, float y, float ox);
void drawLines(float docTop, float docBot, float screenTop, float ox);
void drawContent();
void drawFooter();
void drawChip();
void drawToast();
void drawGear(float cx, float cy, float r, Color c, Color hole);
void drawBar();
void drawToc();
void panelView();
void panelText();
void panelGoto();
std::string* fieldStr(int id);
App::Editor& edOf(int id);
size_t fieldMax(int id);
bool shiftDown();
void edSync(int id, const std::string& s);


enum EdAct { ED_UNDO = 1, ED_REDO, ED_CUT, ED_COPY, ED_PASTE, ED_ALL };void edDone(int id, std::string& s, bool changed);
void editAction(int id, int act);
bool editorKey(int id, int c, bool ctrl, bool shift);
bool edInsertChar(int id, int ch);
void openFieldMenu(int id);
void edPointer(int id, std::string& s, const std::vector<int>& b, const std::vector<float>& xs, float tx, int kind, bool mapClick);
void editField(int id, std::string& s, Rectangle hit, float tx, float tw, float cpad = 0.25f);
void ctxClose();
std::string searchTerm(const std::string& in);
bool hasLetters(const std::string& t);
void searchOnline(const std::string& selection);
void searchSelection();
void openReaderMenu(Vector2 m);
void drawCtxMenu();
void panelFind();
void panelLib();
void panelInfo();
void panelHelp();
void drawEmpty();
std::vector<std::string> wrapText(const std::string& s, float maxW, int st, int px, int maxLines);
std::string agoText(long long t);
std::string seriesText(const Recent& e);
void installCover(covers::Result& r);
const Texture2D* coverTex(Recent& e);
void pumpCovers();
void evictCovers();
void drawCover(Recent& e, Rectangle r, bool missing);
void progressBar(float x, float y, float w, float v);
void openCard(const std::string& p);
void drawCard(Recent& e, Rectangle r, float coverH);
void field(Rectangle r, std::string& s, int id, const char* ph, float rightPad = 0);


extern const char* SORTS[5];

extern const char* DIMS[4];
bool lessBook(const Recent& x, const Recent& y, bool bySeries);
float drawGrid(const std::vector<int>& idx, float x0, float y, float cw, float cardW, int cols, float gap, float coverH, float cardH);
void drawHome();
void chipFlow(const std::vector<std::string>& items, float w, int maxRows, std::vector<Rectangle>& out, int& rows, const std::vector<bool>* on = nullptr);
std::vector<std::string> wrapChars(const std::string& s, float maxW, int maxLines);
void openLinkNow();
void drawModal();
void panelSettings();
float homeMax();
void homeScrollBy(float d);
void drawMidMarker();
void render();
void onKey(int c);
int tocRowAt(Vector2 m);
void startSelection(Vector2 m, double now);
void onMouse(double now);

}  // namespace app
