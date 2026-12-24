#include "app.h"

namespace app {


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
}  // namespace app
