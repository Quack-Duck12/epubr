#include "app.h"

namespace app {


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
}  // namespace app
