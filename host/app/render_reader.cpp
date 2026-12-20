#include "app.h"

namespace app {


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
}  // namespace app
