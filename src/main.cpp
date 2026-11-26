// epubr - minimal EPUB reader. raylib + stb_truetype + miniz.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <unordered_map>

#include "raylib.h"
#include "doc.h"
#include "epub.h"
#include "font.h"
#include "layout.h"
#include "xml.h"

namespace {

struct Theme { Color bg, fg, dim, accent, panel; };
const Theme THEMES[3] = {
    {{251, 250, 246, 255}, {34, 34, 36, 255}, {140, 140, 136, 255}, {176, 78, 42, 255}, {240, 238, 231, 255}},   // paper
    {{244, 236, 216, 255}, {67, 52, 34, 255}, {150, 130, 104, 255}, {160, 82, 36, 255}, {234, 224, 198, 255}},   // sepia
    {{22, 24, 29, 255}, {200, 203, 211, 255}, {104, 108, 118, 255}, {224, 138, 92, 255}, {30, 33, 40, 255}},     // night
};

struct App {
    Fonts fonts;
    std::unique_ptr<Epub> book;
    std::string bookPath, err;
    int chap = 0;
    Chapter doc;
    Layout lay;
    std::vector<double> cum;
    double total = 1;

    float scroll = 0, target = 0, maxScroll = 0;
    int W = 0, H = 0;
    float dpi = 1;
    int fontPt = 20, theme = 0;
    float left = 0, colW = 0, viewH = 0, footerH = 0;
    int bodyPx = 20, uiPx = 14;

    bool tocOpen = false, helpOpen = false, dirty = true, running = true;
    int tocSel = 0;
    float tocScroll = 0;

    std::unordered_map<std::string, std::pair<int, int>> dims;
    std::unordered_map<std::string, Texture2D> imgTex;

    std::string statePath, shotPath;
    std::vector<std::pair<std::string, std::pair<int, float>>> saved;  // path -> (chapter, scroll/height)
} A;

const Theme& TH() { return THEMES[A.theme]; }

// ---------------------------------------------------------------- persistence
std::string configDir() {
    std::string d;
#ifdef _WIN32
    if (const char* a = getenv("APPDATA")) d = std::string(a) + "/epubr";
#else
    if (const char* x = getenv("XDG_CONFIG_HOME")) d = std::string(x) + "/epubr";
    else if (const char* h = getenv("HOME")) d = std::string(h) + "/.config/epubr";
#endif
    return d;
}

void loadState() {
    std::string dir = configDir();
    if (dir.empty()) return;
    MakeDirectory(dir.c_str());
    A.statePath = dir + "/state.txt";
    std::ifstream in(A.statePath);
    std::string line;
    while (std::getline(in, line)) {
        std::vector<std::string> f;
        std::stringstream ss(line);
        std::string x;
        while (std::getline(ss, x, '\t')) f.push_back(x);
        if (f.size() >= 4 && f[0] == "S") {
            A.fontPt = std::clamp(atoi(f[1].c_str()), 10, 48);
            A.theme = std::clamp(atoi(f[2].c_str()), 0, 2);
            A.fonts.setSans(atoi(f[3].c_str()) != 0);
        } else if (f.size() >= 4 && f[0] == "B") {
            A.saved.push_back({f[1], {atoi(f[2].c_str()), (float)atof(f[3].c_str())}});
        }
    }
}

void saveState() {
    if (A.statePath.empty()) return;
    if (A.book) {
        float frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
        A.saved.erase(std::remove_if(A.saved.begin(), A.saved.end(), [](auto& e) { return e.first == A.bookPath; }), A.saved.end());
        A.saved.insert(A.saved.begin(), {A.bookPath, {A.chap, frac}});
        if (A.saved.size() > 100) A.saved.resize(100);
    }
    std::ofstream out(A.statePath, std::ios::trunc);
    out << "S\t" << A.fontPt << '\t' << A.theme << '\t' << (A.fonts.isSans() ? 1 : 0) << '\n';
    for (auto& e : A.saved) out << "B\t" << e.first << '\t' << e.second.first << '\t' << e.second.second << '\n';
}

// ---------------------------------------------------------------- images
// Read pixel size from file header without decoding. Returns file extension for raylib, or null.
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

const Texture2D* imgTexture(const std::string& path) {
    auto it = A.imgTex.find(path);
    if (it == A.imgTex.end()) {
        Texture2D t{};
        std::string data;
        int w, h;
        if (A.book && A.book->read(path, data)) {
            if (const char* ext = imageInfo(data, w, h)) {
                Image im = LoadImageFromMemory(ext, (const unsigned char*)data.data(), (int)data.size());
                if (im.data) { t = LoadTextureFromImage(im); UnloadImage(im); SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); }
            }
        }
        it = A.imgTex.emplace(path, t).first;
    }
    return it->second.id ? &it->second : nullptr;
}

void clearImages() {
    for (auto& kv : A.imgTex) if (kv.second.id) UnloadTexture(kv.second);
    A.imgTex.clear();
}

// ---------------------------------------------------------------- layout / navigation
void metrics() {
    A.W = GetScreenWidth();
    A.H = GetScreenHeight();
    A.dpi = std::clamp(GetWindowScaleDPI().x, 1.0f, 4.0f);
    A.bodyPx = (int)std::lround(A.fontPt * A.dpi);
    A.uiPx = (int)std::lround(14 * A.dpi);
    A.footerH = A.uiPx * 2.3f;
    A.viewH = A.H - A.footerH;
    A.colW = std::min<float>(A.W - A.bodyPx * 2.0f, A.bodyPx * 34.0f);
    A.colW = std::max<float>(A.colW, A.bodyPx * 8.0f);
    A.left = std::floor((A.W - A.colW) / 2);
}

void relayout(float frac) {  // frac = scroll / height to preserve, or <0 to compute
    metrics();
    if (frac < 0) frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
    if (!A.book) return;
    LayoutIn in{A.colW, A.bodyPx, 1.5f, A.viewH * 0.9f, A.dpi, A.bodyPx * 1.2f, A.bodyPx * 4.0f};
    layoutChapter(A.fonts, A.doc, in, imgDims, A.lay);
    A.maxScroll = std::max(0.0f, A.lay.height - A.viewH);
    A.scroll = A.target = std::clamp(frac * A.lay.height, 0.0f, A.maxScroll);
    A.dirty = true;
}

void openChapter(int idx, float frac = 0, const std::string& frag = "", bool end = false) {
    if (!A.book) return;
    idx = std::clamp(idx, 0, (int)A.book->spine.size() - 1);
    A.chap = idx;
    std::string html;
    A.book->read(A.book->spine[idx], html);
    size_t sl = A.book->spine[idx].rfind('/');
    parseChapter(html, sl == std::string::npos ? "" : A.book->spine[idx].substr(0, sl), A.doc);
    clearImages();
    relayout(frac);
    if (!frag.empty()) {
        auto it = A.doc.anchors.find(frag);
        if (it != A.doc.anchors.end() && it->second < (int)A.lay.blockY.size())
            A.scroll = A.target = std::clamp(A.lay.blockY[it->second] - A.bodyPx, 0.0f, A.maxScroll);
    }
    if (end) A.scroll = A.target = A.maxScroll;
    A.dirty = true;
}

void gotoChapter(int idx, bool end = false) {
    if (!A.book || idx < 0 || idx >= (int)A.book->spine.size()) return;
    openChapter(idx, 0, "", end);
    saveState();
}

bool openBook(const std::string& argPath) {
    std::string path = argPath;
    char buf[4096];
#ifdef _WIN32
    if (_fullpath(buf, argPath.c_str(), sizeof buf)) path = buf;
#else
    if (realpath(argPath.c_str(), buf)) path = buf;
#endif
    auto nb = std::make_unique<Epub>();
    std::string err;
    if (!nb->load(path.c_str(), err)) {
        A.err = err + ": " + path;
        A.dirty = true;
        return false;
    }
    saveState();
    clearImages();
    A.dims.clear();
    A.err.clear();
    A.book = std::move(nb);
    A.bookPath = path;
    A.cum.clear();
    A.total = 0;
    for (double s : A.book->sizes) { A.cum.push_back(A.total); A.total += s; }
    int ch = 0;
    float frac = 0;
    for (auto& e : A.saved) if (e.first == path) { ch = e.second.first; frac = e.second.second; break; }
    A.tocOpen = false;
    A.lay.height = 0;
    SetWindowTitle((A.book->title + " - epubr").c_str());
    openChapter(ch, frac);
    return true;
}

void scrollBy(float d) { A.target = std::clamp(A.target + d, 0.0f, A.maxScroll); A.dirty = true; }

void pageDown() {
    if (A.target >= A.maxScroll - 1) {
        if (A.book && A.chap + 1 < (int)A.book->spine.size()) gotoChapter(A.chap + 1);
    } else scrollBy(A.viewH * 0.9f);
}
void pageUp() {
    if (A.target <= 1) { if (A.chap > 0) gotoChapter(A.chap - 1, true); }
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

float progress() {
    if (!A.book) return 0;
    float f = A.maxScroll > 0 ? A.scroll / A.maxScroll : 1;
    return (float)((A.cum[A.chap] + A.book->sizes[A.chap] * f) / A.total);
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

// ---------------------------------------------------------------- render
void drawContent() {
    const Theme& t = TH();
    BeginScissorMode(0, 0, A.W, (int)A.viewH);
    auto& L = A.lay;
    auto it = std::lower_bound(L.lines.begin(), L.lines.end(), A.scroll, [](const Line& l, float s) { return l.y + l.h < s; });
    for (; it != L.lines.end() && it->y < A.scroll + A.viewH; ++it) {
        const Line& ln = *it;
        float y = ln.y - A.scroll;
        if (ln.kind == 1) {
            if (const Texture2D* tx = imgTexture(L.images[ln.img]))
                DrawTexturePro(*tx, Rectangle{0, 0, (float)tx->width, (float)tx->height},
                               Rectangle{A.left + ln.x, y, ln.w, ln.h}, Vector2{0, 0}, 0, WHITE);
        } else if (ln.kind == 2) {
            Color c = t.dim; c.a = 120;
            fill(A.left + ln.x, std::floor(y + ln.h / 2), ln.w, std::max(1.0f, A.dpi), c);
        } else {
            for (uint32_t i = ln.w0; i < ln.w0 + ln.n; ++i) {
                const Word& w = L.words[i];
                A.fonts.draw(L.pool.data() + w.off, w.len, A.left + w.x, ln.base - A.scroll, w.style, w.px, t.fg);
            }
        }
    }
    A.fonts.flush();
    EndScissorMode();
}

void drawFooter() {
    const Theme& t = TH();
    float y0 = A.viewH;
    fill(0, y0, A.W, A.footerH, t.bg);
    float th = std::max(2.0f, std::floor(A.dpi * 2));
    Color tr = t.dim; tr.a = 50;
    fill(0, y0, A.W, th, tr);
    fill(0, y0, A.W * progress(), th, t.accent);
    int px = (int)(A.uiPx * 0.9f);
    float base = baselineIn(y0 + th, A.footerH - th, 0, px);
    float pad = A.uiPx * 1.2f;
    char right[64];
    snprintf(right, sizeof right, "%d/%d  %d%%", A.chap + 1, (int)A.book->spine.size(), (int)(progress() * 100));
    float rw = textW(right, 0, px);
    text(right, A.W - pad - rw, base, 0, px, t.dim);
    text(fit(chapterTitle(), A.W - rw - pad * 3, 0, px), pad, base, 0, px, t.dim);
}

void drawToc() {
    const Theme& t = TH();
    fill(0, 0, A.W, A.H, Color{0, 0, 0, 100});
    float pw = std::min<float>(A.W * 0.92f, 440 * A.dpi);
    fill(0, 0, pw, A.H, t.panel);
    float rowH = A.uiPx * 2.3f, headH = A.uiPx * 3.2f, pad = A.uiPx * 1.2f;
    text(fit(A.book->title, pw - pad * 2, ST_BOLD, A.uiPx), pad, baselineIn(0, headH, ST_BOLD, A.uiPx), ST_BOLD, A.uiPx, t.fg);
    Color line = t.dim; line.a = 70;
    fill(pad, headH - 1, pw - pad * 2, std::max(1.0f, A.dpi), line);
    A.fonts.flush();
    BeginScissorMode(0, (int)headH, (int)pw, (int)(A.H - headH));
    int cur = currentTocIndex();
    auto& toc = A.book->toc;
    for (size_t i = 0; i < toc.size(); ++i) {
        float y = headH + i * rowH - A.tocScroll;
        if (y + rowH < headH || y > A.H) continue;
        if ((int)i == A.tocSel) { Color s = t.accent; s.a = 38; fill(0, y, pw, rowH, s); }
        if ((int)i == cur) fill(0, y + rowH * 0.2f, std::max(3.0f, 3 * A.dpi), rowH * 0.6f, t.accent);
        float ind = pad + toc[i].level * A.uiPx * 1.2f;
        int st = (int)i == cur ? ST_BOLD : 0;
        text(fit(toc[i].label, pw - ind - pad, st, A.uiPx), ind, baselineIn(y, rowH, st, A.uiPx), st, A.uiPx, t.fg);
    }
    A.fonts.flush();
    EndScissorMode();
}

void drawHelp() {
    const Theme& t = TH();
    static const char* K[][2] = {
        {"Space  PgDn  Right", "page down"}, {"PgUp  Shift+Space  Left", "page up"},
        {"Up Down  J K", "scroll"},          {"Home  End", "chapter start / end"},
        {"N  ]   /   P  [", "next / previous chapter"}, {"T  Tab", "table of contents"},
        {"+  -  0", "text size"},            {"D", "theme: paper, sepia, night"},
        {"F", "serif / sans"},               {"F11", "fullscreen"},
        {"Q", "quit"},
    };
    int n = (int)(sizeof K / sizeof K[0]);
    int px = A.uiPx;
    float rowH = px * 1.9f, bw = std::min<float>(A.W * 0.94f, px * 38.0f), bh = rowH * (n + 2);
    float x = (A.W - bw) / 2, y = (A.H - bh) / 2;
    fill(0, 0, A.W, A.H, Color{0, 0, 0, 100});
    fill(x, y, bw, bh, t.panel);
    for (int i = 0; i < n; ++i) {
        float ry = y + rowH * (i + 1);
        text(K[i][0], x + px * 1.5f, baselineIn(ry, rowH, 0, px), 0, px, t.accent);
        text(K[i][1], x + bw * 0.5f, baselineIn(ry, rowH, 0, px), 0, px, t.fg);
    }
}

void drawEmpty() {
    const Theme& t = TH();
    int px = (int)std::lround(20 * A.dpi);
    std::string a = "Drop an .epub file here", b = "Press ? for keys";
    text(a, (A.W - textW(a, ST_BOLD, px)) / 2, A.H / 2.0f, ST_BOLD, px, t.fg);
    text(b, (A.W - textW(b, 0, A.uiPx)) / 2, A.H / 2.0f + px * 1.8f, 0, A.uiPx, t.dim);
    if (!A.err.empty()) {
        std::string e = fit(A.err, A.W - A.uiPx * 2.0f, 0, A.uiPx);
        text(e, (A.W - textW(e, 0, A.uiPx)) / 2, A.H / 2.0f + px * 3.4f, 0, A.uiPx, t.accent);
    }
}

void render() {
    const Theme& t = TH();
    BeginDrawing();
    ClearBackground(t.bg);
    if (A.book) { drawContent(); drawFooter(); } else drawEmpty();
    if (A.tocOpen && A.book) drawToc();
    if (A.helpOpen) drawHelp();
    A.fonts.flush();
    if (!A.shotPath.empty()) {  // dev: export one frame and quit
        Image im = LoadImageFromScreen();
        ExportImage(im, A.shotPath.c_str());
        UnloadImage(im);
        A.running = false;
    }
    EndDrawing();
}

// ---------------------------------------------------------------- input
void tocEnsureVisible() {
    float rowH = A.uiPx * 2.3f, headH = A.uiPx * 3.2f, view = A.H - headH;
    float top = A.tocSel * rowH, bot = top + rowH;
    if (top < A.tocScroll) A.tocScroll = top;
    if (bot > A.tocScroll + view) A.tocScroll = bot - view;
}
void tocClamp() {
    float rowH = A.uiPx * 2.3f, headH = A.uiPx * 3.2f;
    float maxS = std::max(0.0f, A.book->toc.size() * rowH - (A.H - headH));
    A.tocScroll = std::clamp(A.tocScroll, 0.0f, maxS);
}
void tocOpenAt(int i) {
    auto& e = A.book->toc[i];
    A.tocOpen = false;
    openChapter(e.spine, 0, e.frag);
    saveState();
}
void changeSize(int pt) {
    A.fontPt = std::clamp(pt, 10, 48);
    relayout(-1);
    saveState();
}

void onKey(int c) {
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    if (c == KEY_Q && !A.tocOpen) { A.running = false; return; }
    if (c == KEY_F11 || (c == KEY_ENTER && alt)) { ToggleBorderlessWindowed(); A.dirty = true; return; }
    if (c == KEY_F1 || (c == KEY_SLASH && shift) || c == KEY_H) { A.helpOpen = !A.helpOpen; A.dirty = true; return; }
    if (A.helpOpen) { if (c == KEY_ESCAPE) { A.helpOpen = false; A.dirty = true; } return; }
    if (c == KEY_D) { A.theme = (A.theme + 1) % 3; A.dirty = true; saveState(); return; }
    if (c == KEY_F) { if (A.fonts.toggleFamily()) { relayout(-1); saveState(); } return; }
    if (c == KEY_EQUAL || c == KEY_KP_ADD) { changeSize(A.fontPt + 1); return; }
    if (c == KEY_MINUS || c == KEY_KP_SUBTRACT) { changeSize(A.fontPt - 1); return; }
    if (c == KEY_ZERO || c == KEY_KP_0) { changeSize(20); return; }
    if (!A.book) return;

    if (A.tocOpen) {
        int n = (int)A.book->toc.size();
        int page = std::max(1, (int)((A.H - A.uiPx * 3.2f) / (A.uiPx * 2.3f)) - 1);
        switch (c) {
            case KEY_ESCAPE: case KEY_T: case KEY_TAB: A.tocOpen = false; break;
            case KEY_UP: case KEY_K: A.tocSel = std::max(0, A.tocSel - 1); break;
            case KEY_DOWN: case KEY_J: A.tocSel = std::min(n - 1, A.tocSel + 1); break;
            case KEY_PAGE_UP: A.tocSel = std::max(0, A.tocSel - page); break;
            case KEY_PAGE_DOWN: A.tocSel = std::min(n - 1, A.tocSel + page); break;
            case KEY_HOME: A.tocSel = 0; break;
            case KEY_END: A.tocSel = n - 1; break;
            case KEY_ENTER: case KEY_KP_ENTER: tocOpenAt(A.tocSel); break;
            default: return;
        }
        if (A.tocOpen) tocEnsureVisible();
        A.dirty = true;
        return;
    }

    switch (c) {
        case KEY_T: case KEY_TAB:
            A.tocOpen = true; A.tocSel = currentTocIndex(); A.tocScroll = 0; tocEnsureVisible(); tocClamp(); A.dirty = true; break;
        case KEY_SPACE: shift ? pageUp() : pageDown(); break;
        case KEY_PAGE_DOWN: case KEY_RIGHT: pageDown(); break;
        case KEY_PAGE_UP: case KEY_LEFT: pageUp(); break;
        case KEY_DOWN: case KEY_J: scrollBy(A.bodyPx * 3.0f); break;
        case KEY_UP: case KEY_K: scrollBy(-A.bodyPx * 3.0f); break;
        case KEY_HOME: A.target = 0; A.dirty = true; break;
        case KEY_END: A.target = A.maxScroll; A.dirty = true; break;
        case KEY_N: case KEY_RIGHT_BRACKET: gotoChapter(A.chap + 1); break;
        case KEY_P: case KEY_LEFT_BRACKET: gotoChapter(A.chap - 1); break;
        default: break;
    }
}

int tocRowAt(Vector2 m) {
    float pw = std::min<float>(A.W * 0.92f, 440 * A.dpi), rowH = A.uiPx * 2.3f, headH = A.uiPx * 3.2f;
    if (m.x > pw || m.y < headH) return -1;
    int i = (int)((m.y - headH + A.tocScroll) / rowH);
    return i >= 0 && i < (int)A.book->toc.size() ? i : -1;
}

void onMouse() {
    Vector2 wheel = GetMouseWheelMoveV();
    if (wheel.y != 0 && !A.helpOpen) {
        if (A.tocOpen && A.book) { A.tocScroll -= wheel.y * A.uiPx * 3; tocClamp(); A.dirty = true; }
        else scrollBy(-wheel.y * A.bodyPx * 3.0f);
    }
    if (!A.tocOpen || !A.book) {
        if (A.helpOpen && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) { A.helpOpen = false; A.dirty = true; }
        return;
    }
    Vector2 m = GetMousePosition(), d = GetMouseDelta();
    if (d.x != 0 || d.y != 0) {
        int i = tocRowAt(m);
        if (i >= 0 && i != A.tocSel) { A.tocSel = i; A.dirty = true; }
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        float pw = std::min<float>(A.W * 0.92f, 440 * A.dpi);
        if (m.x > pw) { A.tocOpen = false; A.dirty = true; }
        else { int i = tocRowAt(m); if (i >= 0) tocOpenAt(i); }
    }
}

}  // namespace

int main(int argc, char** argv) {
    std::string file;
    int shotChap = -1, shotTheme = -1;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--shot" && i + 1 < argc) A.shotPath = argv[++i];           // dev: render one frame to image, exit
        else if (a == "--chapter" && i + 1 < argc) shotChap = atoi(argv[++i]);
        else if (a == "--theme" && i + 1 < argc) shotTheme = atoi(argv[++i]);
        else if (a == "-h" || a == "--help") { printf("usage: epubr [book.epub]\n"); return 0; }
        else file = a;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(900, 1000, "epubr");
#ifdef _WIN32
    Image appIcon = LoadImage("assets/app_icon.png");
    if (appIcon.data) { SetWindowIcon(appIcon); UnloadImage(appIcon); }
#endif
    SetExitKey(KEY_NULL);
    SetWindowMinSize(320, 240);

    std::string err;
    if (!A.fonts.init(err)) {
        fprintf(stderr, "epubr: %s\n", err.c_str());
        CloseWindow();
        return 1;
    }
    loadState();
    if (shotTheme >= 0) A.theme = shotTheme;
    metrics();
    if (!file.empty()) openBook(file);
    if (!A.shotPath.empty() && shotChap >= 0 && A.book) openChapter(shotChap);

    double last = GetTime();
    while (A.running && !WindowShouldClose()) {
        if (IsFileDropped()) {
            FilePathList f = LoadDroppedFiles();
            if (f.count > 0) openBook(f.paths[0]);
            UnloadDroppedFiles(f);
        }
        if (GetScreenWidth() != A.W || GetScreenHeight() != A.H) relayout(-1);
        int k;
        while ((k = GetKeyPressed()) != 0) onKey(k);
        onMouse();

        double now = GetTime(), dt = now - last;
        last = now;
        bool animating = std::fabs(A.target - A.scroll) > 0.3f;
        if (animating) {
            A.scroll += (A.target - A.scroll) * (float)(1.0 - std::exp(-std::min(dt, 0.1) * 22.0));
            if (std::fabs(A.target - A.scroll) <= 0.3f) A.scroll = A.target;
            A.dirty = true;
        }
        if (A.dirty) { A.dirty = false; render(); }   // EndDrawing polls events
        else { PollInputEvents(); WaitTime(0.008); }  // idle: ~0% CPU
    }
    saveState();
    clearImages();
    A.fonts.shutdown();
    CloseWindow();
    return 0;
}
