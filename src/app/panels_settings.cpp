#include "app.h"

namespace app {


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
    auto searchHint = wrapText("Right-click a word in a book and choose Search online, or press Ctrl+D. The sites come from the search modules in epubr's modules folder.", ciw, 0, sp, 3);
    size_t nerr = std::min<size_t>(themeErrors.size(), 3);
    std::string tdir = themesDir(), fdir = fontsDir();
    size_t nThemes = THEMES.size(), nFonts = fontlib::packedFontCount();

    // card heights, so the panel can be sized before anything is drawn
    float hBooks = cTop + titleH + fh + u * 0.5f + bh + u * 0.6f + booksHint.size() * lh + u * 0.4f + bh + cBot;
    auto hFolder = [&](size_t hint, size_t errs) { return cTop + titleH + lh + lh + u * 0.5f + bh + u * 0.6f + hint * lh + errs * lh + cBot; };
    float hThemes = hFolder(themeHint.size(), nerr), hFonts = hFolder(fontHint.size(), 0), hLog = hFolder(logHint.size(), 0) + u * 0.4f + bh;
    float hSearch = cTop + titleH + bh + u * 0.6f + searchHint.size() * lh + cBot;
    float hDanger = cTop + titleH + bh + u * 0.6f + resetHint.size() * lh + cBot;
    float h = pad + hBooks + gap + hThemes + gap + hFonts + gap + hLog + gap + hSearch + gap + hDanger + pad;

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

    // ---- search provider (the choices come from the search modules)
    {
        float x = card(hSearch, false);
        title("SEARCH ONLINE", x, t.dim);
        float yy = y + cTop + titleH;
        const EpubrSearchApi* cur = modules::search();
        std::string lab = cur ? std::string("Search with: ") + cur->label : std::string("No search module installed");
        if (btnO(Rectangle{x, yy, ciw, bh}, lab.c_str()) && modules::searchProviders().size() > 1) defer([] {
            auto& v = modules::searchProviders();
            const EpubrSearchApi* c = modules::search();
            size_t i = 0;
            while (i < v.size() && v[i] != c) ++i;
            const EpubrSearchApi* n = v[(i + 1) % v.size()];
            modules::setSetting("search.provider", n->id);
            saveState();
            toast(std::string("Search online now uses ") + n->label);
        });
        yy += bh + u * 0.6f;
        for (auto& l : searchHint) { label(l, x, yy, lh, 0, sp, t.dim); yy += lh; }
        y += hSearch + gap;
    }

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
}  // namespace app
