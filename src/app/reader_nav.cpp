#include "app.h"

namespace app {


// ---------------------------------------------------------------- selection / find state
void clearSel() { A.selecting = false; A.selActive = false; A.selA = A.selB = Pos(); A.chipScroll = -1; A.dirty = true; }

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

void openChapter(int idx, float frac, const std::string& frag, bool end) {
    if (!A.book) return;
    int asked = idx;
    idx = std::clamp(idx, 0, (int)A.book->spine.size() - 1);
    if (idx != asked) elog::warn("Chapter " + std::to_string(asked + 1) + " was asked for but the book has " + std::to_string(A.book->spine.size()) + " chapter(s): opening chapter " + std::to_string(idx + 1) + " instead [clamped]");
    elog::Op op("open chapter", std::to_string(idx + 1) + "/" + std::to_string(A.book->spine.size()) + " \"" + A.book->spine[idx] + "\" frac=" + std::to_string(frac) + (frag.empty() ? std::string() : " fragment=#" + frag), true);
    A.chap = idx;
    DocEnv env;
    env.useBookCss = A.bookCss;
    bookfonts::attach(env, A.book.get(), A.fonts, &A.bookFonts, &A.sysFonts, &A.packFonts);
    try {
        std::string why;
        if (!A.book->loadChapter(idx, env, A.doc, why)) {
            op.fail("Chapter " + std::to_string(idx + 1) + " \"" + A.book->spine[idx] + "\" could not be read or formatted: " + why, "showing an empty page");
            A.doc = Chapter();
            toast("This chapter could not be read");
        } else {
            bookfonts::noteChapter(A.fonts, A.doc, idx + 1, A.book->spine[idx]);
            op.debug("parsed: " + std::to_string(A.doc.blocks.size()) + " blocks, " + std::to_string(A.doc.links.size()) + " links, " + std::to_string(A.doc.anchors.size()) + " anchors");
            if (A.doc.blocks.empty() && A.book->sizes[idx] > 200) op.warn("chapter markup is " + std::to_string((long long)A.book->sizes[idx]) + " bytes but produced no blocks: the page will be blank");
        }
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

void gotoChapter(int idx, bool end) {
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
    std::string home = plat::homeDir();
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
    A.book.reset(); A.fonts.clearBookFonts(); A.saved.clear(); A.marks.clear(); A.ignored.clear(); A.covers.clear();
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
}  // namespace app
