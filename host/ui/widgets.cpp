#include "../app/app.h"

namespace app {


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

std::string fmtBytes(long long b) {
    char buf[32];
    if (b >= 1024 * 1024) snprintf(buf, sizeof buf, "%.1f MB", b / 1048576.0);
    else snprintf(buf, sizeof buf, "%lld KB", b / 1024);
    return buf;
}

// ---------------------------------------------------------------- widgets (immediate mode)
bool inR(Rectangle r) { return !A.block && CheckCollisionPointRec(A.mouse, r) && CheckCollisionPointRec(A.mouse, A.clipR); }

bool btnBase(Rectangle r, const std::string& s, bool active, bool outline, int px, bool rep) {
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
bool btn(Rectangle r, const std::string& s, bool active) { return btnBase(r, s, active, false, 0); }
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
}  // namespace app
