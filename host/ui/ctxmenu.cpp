#include "../app/app.h"

namespace app {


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

void searchOnline(const std::string& selection) {
    std::string term = searchTerm(selection);
    if (!hasLetters(term)) { toast("Select a word to search for"); return; }
    const EpubrSearchApi* se = modules::search();   // which address is built is up to the search module the user chose
    if (!se) { toast("No search module is installed"); return; }
    std::string url = plat::text([&](char* o, size_t c) { return se->build_url(term.c_str(), o, c); }), err;
    if (url.empty()) { toast("The search module could not build an address"); return; }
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
}  // namespace app
