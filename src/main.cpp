// epubr - minimal EPUB reader. Startup and the main loop; everything else is in src/app and src/ui.
#include "app/app.h"

using namespace app;

// raylib warnings and errors (failed image loads, file errors...) go to the epubr log too
void raylibLog(int level, const char* text, va_list args) {
    if (level < LOG_WARNING) return;
    char buf[1024];
    vsnprintf(buf, sizeof buf, text, args);
    elog::write(level >= LOG_ERROR ? "ERROR" : "WARN ", std::string("raylib: ") + buf);
}

int main(int argc0, char** argv0) {
    // Build step, handled before any module is loaded: record the module files of a folder as shipped.
    if (argc0 >= 3 && std::string(argv0[1]) == "--write-module-manifest") {
        std::string err;
        if (modules::writeManifest(argv0[2], std::vector<std::string>(argv0 + 3, argv0 + argc0), err)) return 0;
        fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    std::string fatal;
    if (!modules::loadPlatform(fatal)) { modules::showFatal(fatal); return 1; }   // the log needs the platform module (folders, time)
    elog::init(configDir());
    bool argsWide = false;
    std::vector<std::string> argStore = pu::commandLineArgs(argc0, argv0, &argsWide);
    std::vector<char*> argPtrs;
    for (auto& a : argStore) argPtrs.push_back(&a[0]);
    argPtrs.push_back(nullptr);
    int argc = (int)argStore.size();
    char** argv = argPtrs.data();
    elog::installCrashReport();
    std::set_terminate([] {
        std::string what = "unknown";
        try { if (auto p = std::current_exception()) std::rethrow_exception(p); } catch (const std::exception& e) { what = e.what(); } catch (...) {}
        elog::error("Unhandled exception, epubr is closing: " + what + " | last steps: " + elog::crumbs());
        std::abort();
    });
    bool interactive = true;
    for (int i = 1; i < argc; ++i)
        if (std::string(argv[i]) == "--modules-info" || std::string(argv[i]) == "--help" || std::string(argv[i]) == "-h") interactive = false;
    if (!modules::loadRest(fatal, interactive)) {
        if (modules::exitRequested()) { modules::shutdown(); return 0; } elog::error(fatal); modules::showFatal(fatal); modules::shutdown(); return 1; }   // the modules that did load are shut down too
    elog::info(modules::describe());
    std::string file, shotPanel, shotFind;
    int shotChap = -1, shotTheme = -1, shotDim = -1;
    std::string shotVal;
    bool shotEdit = false, shotMenu = false;
    std::string importDir, devRestore, devBackup;
    bool shotBar = false, shotSelect = false, shotDual = false, shotFull = false, debugArg = false;
    int shotW = 0, shotH = 0;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--shot" && i + 1 < argc) A.shotPath = argv[++i];           // dev: render one frame to image, exit
        else if (a == "--chapter" && i + 1 < argc) shotChap = atoi(argv[++i]);
        else if (a == "--theme" && i + 1 < argc) shotTheme = atoi(argv[++i]);
        else if (a == "--panel" && i + 1 < argc) shotPanel = argv[++i];
        else if (a == "--find" && i + 1 < argc) shotFind = argv[++i];
        else if (a == "--bar") shotBar = true;
        else if (a == "--debug") debugArg = true;
        else if (a == "--select") shotSelect = true;
        else if (a == "--dual") shotDual = true;
        else if (a == "--fullscreen") shotFull = true;
        else if (a == "--dim" && i + 1 < argc) shotDim = atoi(argv[++i]);
        else if (a == "--val" && i + 1 < argc) shotVal = argv[++i];
        else if (a == "--edit") shotEdit = true;
        else if (a == "--import" && i + 1 < argc) importDir = argv[++i];
        else if (a == "--restore" && i + 1 < argc) devRestore = argv[++i];
        else if (a == "--backup" && i + 1 < argc) devBackup = argv[++i];
        else if (a == "--menu") shotMenu = true;
        else if (a == "--w" && i + 1 < argc) shotW = atoi(argv[++i]);
        else if (a == "--h" && i + 1 < argc) shotH = atoi(argv[++i]);
        else if (a == "--modules-info") { printf("%s", modules::describe().c_str()); modules::shutdown(); return 0; }
        else if (a == "-h" || a == "--help") { printf("usage: epubr [book.epub] [--modules-info]\n"); modules::shutdown(); return 0; }
        else file = a;
    }

    SetTraceLogLevel(LOG_WARNING);
    SetTraceLogCallback(raylibLog);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_VSYNC_HINT);
    InitWindow(shotW > 0 ? shotW : 900, shotH > 0 ? shotH : 1000, "epubr");
    SetExitKey(KEY_NULL);
    SetWindowMinSize(640, 400);
    {
        Image ic = loadPicture(ICON_PNG, sizeof ICON_PNG, nullptr);
        if (ic.data) {
            SetWindowIcon(ic);
            A.logo = LoadTextureFromImage(ic);
            if (A.logo.id) SetTextureFilter(A.logo, TEXTURE_FILTER_BILINEAR);
            UnloadImage(ic);
        }
    }

    std::string err;
    if (!A.fonts.init(err)) {
        fprintf(stderr, "epubr: %s\n", err.c_str());
        CloseWindow();
        return 1;
    }
    loadThemes();
    loadFontFolders();
    loadState();
    if (debugArg || !pu::getenvUtf8("EPUBR_DEBUG").empty()) { A.debugLog = true; elog::setDebug(true); }
    if (argsWide) elog::debug("Command line read as wide characters (UTF-8 arguments)");
    elog::info("epubr started | " +
               std::string(plat::api()->os_name) + (pu::acpCodePage() ? ", ANSI code page " + std::to_string(pu::acpCodePage()) : std::string()) +
               " | library: " + std::to_string(A.saved.size()) + " book(s) | Books folder: " + booksDirectory() +
               (A.scanSub ? " (with subfolders)" : " (no subfolders)"));
    startMissScan();
    autoScan();
    if (!A.shotPath.empty()) { while (!A.importQ.empty()) pumpImport(); startMissScan(); for (int guard = 0; (A.hashScan || A.pagesScan) && guard < 100000; ++guard) { pumpHashScan(); pumpPagesScan(); } }  // dev: finish the background passes
    if (shotTheme >= 0) A.theme = shotTheme;
    if (shotDual) A.dualMode = 1;
    if (shotFull) { A.full = true; A.dualMode = 2; }
    if (shotDim >= 0) A.hDim = shotDim;
    if (!shotVal.empty()) A.hVal = shotVal;
    if (A.shotPath.empty()) covers::start(2);   // cover pictures are prepared on two background threads (the dev screenshot builds them inline)
    metrics();
    if (!file.empty()) openBook(file);
    if (!devBackup.empty()) exportBackupTo(devBackup);
    if (!devRestore.empty()) restoreBackupFrom(devRestore);
    if (!importDir.empty()) { addFolder(importDir); while (!A.importQ.empty()) pumpImport(); if (!A.shotPath.empty()) { startMissScan(); for (int guard = 0; (A.hashScan || A.pagesScan) && guard < 100000; ++guard) { pumpHashScan(); pumpPagesScan(); } } }
    bool shot = !A.shotPath.empty();
    if (shot && !A.book && !A.saved.empty()) {
        if (shotEdit) openEdit(A.saved[0].path);
        if (shotMenu) openMenuFor(A.saved[0].path, Vector2{300, 260});
    }
    if (shot && shotChap >= 0 && A.book) openChapter(shotChap);
    if (shot) {
        if (shotBar) A.pinBar = true;
        if (!shotFind.empty()) A.findQ = shotFind;
        if (shotSelect && A.book && A.lay.words.size() > 40) {
            A.selA = Pos{4, 0}; A.selB = Pos{26, 3}; A.selActive = true; A.chipScroll = A.scroll;
            A.chipPos = Vector2{A.left + A.colW * 0.5f, 300};
        }
        static const char* NAMES[] = {"", "toc", "goto", "find", "view", "text", "lib", "info", "help", "settings"};
        for (int p = 1; p < P_COUNT; ++p) if (shotPanel == NAMES[p]) {
            A.barT = 1;
            // anchor positions come from the first bar draw; render once off-screen to fill them
            A.anchor[p] = A.W * (p == P_VIEW || p == P_TEXT || p == P_INFO || p == P_SET ? 0.75f : 0.2f);
            openPanel((Panel)p);
        }
        if (A.pinBar || !A.book) A.barT = 1;
    }

    double last = GetTime();
    int lastBlink = -1;
    bool hadFocus = true;
    while (A.running && !WindowShouldClose()) {
        double now = GetTime(), dt = std::min(now - last, 0.1);
        last = now;
        if (IsFileDropped()) {
            FilePathList f = LoadDroppedFiles();
            if (f.count == 1 && !pu::isDir(f.paths[0])) openBook(f.paths[0]);
            else for (unsigned i = 0; i < f.count; ++i) {
                if (pu::isDir(f.paths[i])) addFolder(f.paths[i]);
                else if (pu::hasEpubExt(f.paths[i])) A.importQ.push_back(f.paths[i]);
            }
            UnloadDroppedFiles(f);
        }
        if (GetScreenWidth() != A.W || GetScreenHeight() != A.H) relayout(-1);
        else if ((A.frame & 15) == 0 && std::fabs(std::clamp(windowScale(), 1.0f, 4.0f) - A.dpi) > 0.01f) relayout(-1);   // dragged to a monitor with another scale

        int k;
        while ((k = GetKeyPressed()) != 0) onKey(k);
        {  // held keys repeat: page keys ~11/s, scroll keys ~33/s, after a 0.4s delay
            struct Rep { int key; double every; bool down; double next; };
            static Rep REP[] = {{KEY_SPACE, 0.09, false, 0}, {KEY_PAGE_DOWN, 0.09, false, 0}, {KEY_PAGE_UP, 0.09, false, 0},
                                {KEY_RIGHT, 0.09, false, 0}, {KEY_LEFT, 0.09, false, 0}, {KEY_DOWN, 0.03, false, 0},
                                {KEY_UP, 0.03, false, 0}, {KEY_J, 0.03, false, 0}, {KEY_K, 0.03, false, 0},
                                {KEY_BACKSPACE, 0.04, false, 0}, {KEY_DELETE, 0.04, false, 0}};
            for (auto& r : REP) {
                if (!IsKeyDown(r.key)) { r.down = false; continue; }
                if (!r.down) { r.down = true; r.next = now + 0.4; continue; }
                if (now >= r.next) {
                    bool box = (r.key == KEY_LEFT || r.key == KEY_RIGHT) && (A.focus || A.panel == P_FIND);   // the caret moves faster than a page turns
                    r.next = now + (box ? 0.03 : r.every); A.keyRepeat = true; onKey(r.key); A.keyRepeat = false;
                }
            }
        }
        int ch;
        bool typed = false;
        while ((ch = GetCharPressed()) != 0) {
            if (A.ctxOn) continue;
            if (A.panel == P_FIND && ch >= 32) { if (edInsertChar(7, ch)) typed = true; }
            else if (A.swallowSlash && ch == '/') continue;
            else if (A.focus && ch >= 32) edInsertChar(A.focus, ch);
        }
        A.swallowSlash = false;
        if (typed) runFind(true);
        if (!shot) onMouse(now);
        if (!A.book) pumpImport();
        pumpMissScan();
        pumpHashScan();
        pumpPagesScan();
        pumpCovers();
        {  // new files in the Books folder: look again when the window comes back into focus
            bool f = IsWindowFocused();
            if (f && !hadFocus) { loadThemes(); if (fontlib::refreshPackedIfChanged()) refontBook(); A.dirty = true; startMissScan(); if (!A.book) autoScan(); }  // pick up edited theme files and new books
            hadFocus = f;
        }

        // drag-selection autoscroll
        if (A.selecting && A.mouseDown && !dualOn()) {
            float edge = A.uiPx * 2.0f, dy = 0;
            if (A.mouse.y < edge) dy = -A.bodyPx * 0.35f;
            else if (A.mouse.y > A.viewH - edge) dy = A.bodyPx * 0.35f;
            if (dy != 0) {
                A.scroll = A.target = std::clamp(A.scroll + dy, 0.0f, A.maxScroll);
                Pos p = hitPos(A.mouse, 2);
                if (valid(p)) { A.selB = p; A.selActive = !(A.selA == A.selB); }
                A.dirty = true;
            }
        }

        // top bar: shows on hover near the top edge, or while a panel is open
        bool hoverTop = !shot && IsCursorOnScreen() && !A.mouseDown && A.mouse.y >= 0 && A.mouse.y < barH() + (A.barT > 0.5f ? A.uiPx * 0.4f : 0);
        float want = (A.pinBar || A.panel != P_NONE || !A.book || hoverTop) ? 1.0f : 0.0f;
        if (std::fabs(A.barT - want) > 0.001f) {
            A.barT += (want - A.barT) * (float)(1.0 - std::exp(-dt * 18.0));
            if (std::fabs(A.barT - want) < 0.01f) A.barT = want;
            A.dirty = true;
        }

        // scrolling
        if (!A.smooth || dualOn()) {
            if (A.scroll != A.target) { A.scroll = A.target; A.dirty = true; }
        } else if (std::fabs(A.target - A.scroll) > 0.3f) {
            A.scroll += (A.target - A.scroll) * (float)(1.0 - std::exp(-dt * 22.0));
            if (std::fabs(A.target - A.scroll) <= 0.3f) A.scroll = A.target;
            A.dirty = true;
        }

        // home screen: middle-button scrolling (speed grows with the distance from where it was pressed), else easing
        if (!A.book) {
            float mx = homeMax();
            if (A.midScroll) {
                if (!IsMouseButtonDown(MOUSE_BUTTON_MIDDLE) || A.modalOn()) { A.midScroll = false; A.hTarget = A.hScroll; A.dirty = true; }
                else {
                    float d = A.mouse.y - A.midOrigin.y, dead = A.uiPx * 0.8f, ad = std::fabs(d);
                    if (ad > dead) {
                        float e = ad - dead, v = (d < 0 ? -1.0f : 1.0f) * e * (7.0f + e * 0.035f);   // px per second
                        float ns = std::clamp(A.hScroll + v * (float)dt, 0.0f, mx);
                        if (ns != A.hScroll) { A.hScroll = A.hTarget = ns; A.dirty = true; }
                    }
                }
            } else if (!A.smooth) {
                if (A.hScroll != A.hTarget) { A.hScroll = A.hTarget; A.dirty = true; }
            } else if (std::fabs(A.hTarget - A.hScroll) > 0.3f) {
                A.hScroll += (A.hTarget - A.hScroll) * (float)(1.0 - std::exp(-dt * 20.0));
                if (std::fabs(A.hTarget - A.hScroll) <= 0.3f) A.hScroll = A.hTarget;
                A.dirty = true;
            }
        } else if (A.midScroll) A.midScroll = false;

        // toast fade, caret blink
        if (A.toastUntil > 0) { A.dirty = true; if (now >= A.toastUntil) A.toastUntil = 0; }
        if (A.panel == P_FIND || A.focus) { int b = (int)(now * 2); if (b != lastBlink) { lastBlink = b; A.dirty = true; } }

        if (A.dirty) {
            A.dirty = false;
            double rt0 = GetTime();
            render();
            double rms = (GetTime() - rt0) * 1000;
            static double lastSlowLog = -10;
            if (rms > 50 && elog::debugOn() && now - lastSlowLog > 1.0) {   // with Detailed logging on, a frame that stalls says what was on screen
                lastSlowLog = now;
                int covers = 0;
                for (auto& kv : A.covers) if (kv.second.t.id) ++covers;
                elog::debug("Slow frame: " + std::to_string((int)rms) + " ms to draw and present | " + (A.book ? "reading chapter " + std::to_string(A.chap + 1) : std::string("library home")) +
                            " | panel=" + std::to_string((int)A.panel) + " window=" + std::to_string(A.W) + "x" + std::to_string(A.H) + " scale=" + std::to_string(A.dpi).substr(0, 4) +
                            " covers loaded=" + std::to_string(covers) + (A.coverPending ? " (more loading)" : "") + " dual=" + (dualOn() ? "yes" : "no"));
            }
            if (A.deferred) {
                auto f = std::move(A.deferred);
                A.deferred = nullptr;
                try { f(); }
                catch (const std::exception& ex) { elog::error(std::string("An action failed with an exception and was abandoned: ") + ex.what() + " | last steps: " + elog::crumbs()); toast("Something went wrong; details are in the log"); }
                catch (...) { elog::error("An action failed with an unknown exception and was abandoned | last steps: " + elog::crumbs()); toast("Something went wrong; details are in the log"); }
                A.dirty = true;
            }
            if (A.saveFlag) { A.saveFlag = false; saveState(); }
            int cur = MOUSE_CURSOR_DEFAULT;
            if (A.hand || A.overLink >= 0 || (A.book && A.mouse.y >= A.viewH && A.panel == P_NONE) ||
                (A.panel == P_TOC && A.book && tocRowAt(A.mouse) >= 0)) cur = MOUSE_CURSOR_POINTING_HAND;
            else if (A.overText) cur = MOUSE_CURSOR_IBEAM;
            if (A.midScroll) cur = MOUSE_CURSOR_RESIZE_NS;
            if (cur != A.cursor) { A.cursor = cur; SetMouseCursor(cur); }   // raylib allocates a new cursor object on every call
        } else { PollInputEvents(); WaitTime(0.008); }  // idle: ~0% CPU
    }
    saveState();
    if (A.book) { bookfonts::summarize(A.fonts); elog::info("epubr closing with \"" + A.book->title + "\" open at chapter " + std::to_string(A.chap + 1)); }
    else elog::info("epubr closing");
    covers::stop();
    clearImages();
    if (A.logo.id) UnloadTexture(A.logo);
    A.fonts.shutdown();
    modules::shutdown();
    CloseWindow();
    return 0;
}
