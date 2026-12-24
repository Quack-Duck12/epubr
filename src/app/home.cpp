#include "app.h"

namespace app {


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

void field(Rectangle r, std::string& s, int id, const char* ph, float rightPad) {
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
void chipFlow(const std::vector<std::string>& items, float w, int maxRows, std::vector<Rectangle>& out, int& rows, const std::vector<bool>* on) {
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
}  // namespace app
