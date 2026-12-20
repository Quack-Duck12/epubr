#include "app.h"

namespace app {


// ---------------------------------------------------------------- input
void onKey(int c) {
    bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool alt = IsKeyDown(KEY_LEFT_ALT) || IsKeyDown(KEY_RIGHT_ALT);
    bool ctrl = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL);
    if (c == KEY_F11 || (c == KEY_ENTER && alt)) { ToggleBorderlessWindowed(); A.full = !A.full; relayout(-1); A.dirty = true; return; }

    if (A.resetOn) {  // destructive: needs a click, Enter does nothing
        if (c == KEY_ESCAPE) { A.resetOn = false; A.dirty = true; }
        return;
    }
    if (A.linkOn) {
        if (c == KEY_ESCAPE) { A.linkOn = false; A.dirty = true; }
        else if (c == KEY_ENTER || c == KEY_KP_ENTER) openLinkNow();
        return;
    }
    if (A.ctxOn) { if (c == KEY_ESCAPE) ctxClose(); return; }   // the right-click menu takes the keyboard until it closes
    if (A.focus) {  // typing into a Home / Organize / Settings text field
        switch (c) {
            case KEY_ESCAPE: if (A.editOn) closeEdit(); else { A.focus = 0; A.dirty = true; } return;
            case KEY_ENTER: case KEY_KP_ENTER: if (A.editOn) commitEdit(); else if (A.focus == 6) { A.focus = 0; applyBooksPath(); } else { A.focus = 0; A.dirty = true; } return;
            case KEY_TAB:
                if (A.editOn) {
                    A.focus = 2 + ((A.focus - 2 + (shift ? 3 : 1)) % 4);
                    if (std::string* ns = focusStr()) { edSync(A.focus, *ns); textedit::selectAll(A.fieldEd.st, *ns); }   // Tab selects what is in the next box
                    A.dirty = true;
                }
                return;
            default: break;
        }
        editorKey(A.focus, c, ctrl && !alt, shift);
        return;
    }
    if (A.menuOn) { if (c == KEY_ESCAPE) closeMenu(); return; }

    if (A.panel == P_FIND) {
        switch (c) {
            case KEY_ESCAPE: closePanel(); return;
            case KEY_ENTER: case KEY_KP_ENTER: stepMatch(shift ? -1 : 1); return;
            case KEY_DOWN: stepMatch(1); return;
            case KEY_UP: stepMatch(-1); return;
            case KEY_D: if (ctrl && !alt) { searchSelection(); return; } break;
            case KEY_C: if (ctrl && !A.findEd.st.hasSel()) { copySel(); return; } break;   // nothing selected in the box: copy the book's selection, as before
            default: break;
        }
        editorKey(7, c, ctrl && !alt, shift);
        return;
    }

    if (ctrl) {
        switch (c) {
            case KEY_C: copySel(); break;
            case KEY_D: if (A.book) searchSelection(); break;
            case KEY_A: if (A.book) selectAll(); break;
            case KEY_F: if (A.book) openPanel(P_FIND); else { A.focus = 1; A.dirty = true; } break;
            case KEY_O: defer([] { openDialog(); }); break;
            case KEY_B: addMark(); break;
            case KEY_COMMA: togglePanel(P_SET); break;
            case KEY_EQUAL: case KEY_KP_ADD: changeSize(A.fontPt + 1); break;
            case KEY_MINUS: case KEY_KP_SUBTRACT: changeSize(A.fontPt - 1); break;
            case KEY_ZERO: case KEY_KP_0: changeSize(20); break;
            default: break;
        }
        return;
    }

    if (c == KEY_ESCAPE) {
        if (A.panel != P_NONE) closePanel();
        else if (A.selActive) clearSel();
        else if (A.full) { ToggleBorderlessWindowed(); A.full = false; relayout(-1); }
        else if (A.book) defer([] { goHome(); autoScan(); });
        else if (!A.hsQuery.empty()) { A.hsQuery.clear(); A.dirty = true; }
        else A.running = false;  // already Home: quit
        return;
    }
    if (c == KEY_Q) { A.running = false; return; }
    if (c == KEY_F1 || (c == KEY_SLASH && shift) || c == KEY_H) { togglePanel(P_HELP); return; }
    if (c == KEY_D) { A.theme = (A.theme + 1) % (int)THEMES.size(); A.dirty = true; saveState(); return; }
    if (c == KEY_F) { if (A.fonts.toggleFamily()) { relayout(-1); saveState(); } return; }
    if (c == KEY_EQUAL || c == KEY_KP_ADD) { changeSize(A.fontPt + 1); return; }
    if (c == KEY_MINUS || c == KEY_KP_SUBTRACT) { changeSize(A.fontPt - 1); return; }
    if (c == KEY_ZERO || c == KEY_KP_0) { changeSize(20); return; }
    if (c == KEY_W) {
        A.dualMode = (A.dualMode + 1) % 3;
        relayout(-1);
        saveState();
        const char* nm[3] = {"One page", "Two pages", "Two pages in fullscreen"};
        std::string msg = nm[A.dualMode];
        if (A.dualMode != 0 && A.W < A.bodyPx * 36) msg += " (window too narrow)";
        toast(msg);
        return;
    }
    if (c == KEY_M) { A.pinBar = !A.pinBar; A.dirty = true; saveState(); return; }
    if (c == KEY_L) { togglePanel(P_LIB); return; }
    if (c == KEY_V) { togglePanel(P_VIEW); return; }
    if (c == KEY_S) { togglePanel(P_TEXT); return; }
    if (!A.book) {  // Home screen keys
        float page = A.H * 0.8f, u = A.uiPx;
        auto sc = [&](float d) { homeScrollBy(d); };
        if (c == KEY_SLASH) { A.focus = 1; A.swallowSlash = true; A.dirty = true; }
        else if (c == KEY_DOWN || c == KEY_J) sc(u * 4);
        else if (c == KEY_UP || c == KEY_K) sc(-u * 4);
        else if (c == KEY_PAGE_DOWN || c == KEY_SPACE) sc(shift ? -page : page);
        else if (c == KEY_PAGE_UP) sc(-page);
        else if (c == KEY_HOME) sc(-1e9f);
        else if (c == KEY_END) sc(1e9f);
        return;
    }
    if (A.panel == P_NONE && !A.keyRepeat && (c == KEY_BACKSPACE || (alt && c == KEY_LEFT))) { goBack(); return; }
    if (c == KEY_I) { togglePanel(P_INFO); return; }
    if (c == KEY_G) { togglePanel(P_GOTO); return; }
    if (c == KEY_B) { addMark(); return; }
    if (c == KEY_SLASH) { openPanel(P_FIND); return; }

    if (A.panel == P_TOC) {
        int n = (int)A.book->toc.size();
        int page = std::max(1, (int)((A.H - barH() - tocHead()) / tocRow()) - 1);
        switch (c) {
            case KEY_T: case KEY_TAB: closePanel(); break;
            case KEY_UP: case KEY_K: A.tocSel = std::max(0, A.tocSel - 1); break;
            case KEY_DOWN: case KEY_J: A.tocSel = std::min(n - 1, A.tocSel + 1); break;
            case KEY_PAGE_UP: A.tocSel = std::max(0, A.tocSel - page); break;
            case KEY_PAGE_DOWN: A.tocSel = std::min(n - 1, A.tocSel + page); break;
            case KEY_HOME: A.tocSel = 0; break;
            case KEY_END: A.tocSel = n - 1; break;
            case KEY_ENTER: case KEY_KP_ENTER: {
                auto& e = A.book->toc[A.tocSel];
                closePanel();
                openChapter(e.spine, 0, e.frag);
                saveState();
                return;
            }
            default: return;
        }
        if (A.panel == P_TOC) tocEnsureVisible();
        A.dirty = true;
        return;
    }

    switch (c) {
        case KEY_T: case KEY_TAB: openPanel(P_TOC); break;
        case KEY_SPACE: shift ? pageUp() : pageDown(); break;
        case KEY_PAGE_DOWN: case KEY_RIGHT: pageDown(); break;
        case KEY_PAGE_UP: case KEY_LEFT: pageUp(); break;
        case KEY_DOWN: case KEY_J: scrollBy(A.bodyPx * 3.0f); break;
        case KEY_UP: case KEY_K: scrollBy(-A.bodyPx * 3.0f); break;
        case KEY_HOME: if (dualOn()) setLeft(0); else { A.target = 0; A.dirty = true; } break;
        case KEY_END: if (dualOn()) setLeft(((int)A.pageTops.size() - 1) & ~1); else { A.target = A.maxScroll; A.dirty = true; } break;
        case KEY_N: case KEY_RIGHT_BRACKET: gotoChapter(A.chap + 1); break;
        case KEY_P: case KEY_LEFT_BRACKET: gotoChapter(A.chap - 1); break;
        default: break;
    }
}

int tocRowAt(Vector2 m) {
    float top = barH() + tocHead();
    if (m.x > tocPanelW() || m.y < top) return -1;
    int i = (int)((m.y - top + A.tocScroll) / tocRow());
    return i >= 0 && i < (int)A.book->toc.size() ? i : -1;
}

void startSelection(Vector2 m, double now) {
    bool dbl = now - A.lastClickT < 0.35 && std::fabs(m.x - A.lastClickP.x) < 6 && std::fabs(m.y - A.lastClickP.y) < 6;
    A.lastClickT = dbl ? -10 : now;
    A.lastClickP = m;
    A.chipScroll = -1;
    if (dbl) {
        Pos s = hitPos(m, 0);
        if (valid(s)) {
            wordAt(s, A.selA, A.selB);
            A.selActive = true;
            A.selecting = false;
            A.chipScroll = A.scroll;
            A.chipPos = m;
            A.dirty = true;
            return;
        }
    }
    Pos p = hitPos(m, 2);
    if (!valid(p)) { clearSel(); return; }
    A.selA = A.selB = p;
    A.selActive = false;
    A.selecting = true;
    A.dirty = true;
}

void onMouse(double now) {
    Vector2 m = GetMousePosition(), d = GetMouseDelta();
    A.mouse = m;
    bool down = IsMouseButtonDown(MOUSE_BUTTON_LEFT), pressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT),
         released = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
    A.mouseDown = down;
    if (A.holdOn) {  // holding a panel button: fire it again and again
        if (!down || A.panel == P_NONE) A.holdOn = false;
        else if (CheckCollisionPointRec(m, A.holdR) && now >= A.holdNext) { A.click = true; A.clickRepeat = true; A.holdNext = now + 0.07; A.dirty = true; }
    }
    bool moved = d.x != 0 || d.y != 0;
    if (moved && (A.panel != P_NONE || A.barT > 0.01f || down || A.chipScroll >= 0 || !A.book || A.ctxOn)) A.dirty = true;
    if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
        if (A.ctxOn) ctxClose();   // a right-click elsewhere closes the menu and may open the next one
        A.rclick = true;
        A.dirty = true;
        if (A.book && A.panel == P_NONE && !A.modalOn() && m.y < A.viewH && !(A.barT > 0.5f && m.y < barH())) openReaderMenu(m);
    }
    A.pressed = pressed;
    float u = A.uiPx;
    if (!A.book && IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) && !A.modalOn() && A.hContentH > A.H + 1 && m.y > barH() &&
        (A.panel == P_NONE || !CheckCollisionPointRec(m, A.pRect))) {  // hold the middle button on the home screen: scroll by dragging
        A.midScroll = true;
        A.midOrigin = m;
        A.hTarget = A.hScroll;
        A.dirty = true;
    }
    bool onBar = A.barT > 0.5f && m.y < barH();

    Vector2 wheel = GetMouseWheelMoveV();
    if (wheel.y != 0 && A.ctxOn) ctxClose();
    if (wheel.y != 0 && !A.linkOn && !A.resetOn) {
        if (A.panel == P_TOC && A.book && m.x < tocPanelW()) { A.tocScroll -= wheel.y * u * 3; tocClamp(); A.dirty = true; }
        else if (A.panel != P_NONE && A.panel != P_TOC && CheckCollisionPointRec(m, A.pRect)) {
            A.pScroll = std::clamp(A.pScroll - wheel.y * u * 2.5f, 0.0f, std::max(0.0f, A.pContentH - A.pRect.height));
            A.dirty = true;
        } else if (!A.book) {
            if (!A.modalOn() && !A.midScroll) homeScrollBy(-wheel.y * u * 5);
        } else if (A.panel != P_HELP) {
            if (dualOn()) { A.wheelAcc += -wheel.y; if (std::fabs(A.wheelAcc) >= 1.0f) { scrollBy(A.wheelAcc); A.wheelAcc = 0; } }
            else scrollBy(-wheel.y * A.bodyPx * 3.0f);
        }
    }

    if (pressed) {
        A.pressLink = -1;
        if (A.linkOn || A.resetOn || A.ctxOn) { A.click = true; A.dirty = true; }
        else if (onBar) { A.click = true; A.dirty = true; }
        else if (A.panel == P_TOC && A.book) {
            if (m.x > tocPanelW()) closePanel();
            else { int i = tocRowAt(m); if (i >= 0) { auto e = A.book->toc[i]; closePanel(); openChapter(e.spine, 0, e.frag); saveState(); } }
        } else if (A.panel != P_NONE) {
            if (CheckCollisionPointRec(m, A.pRect)) { A.click = true; A.dirty = true; }
            else closePanel();
        } else if (!A.book) { A.click = true; A.dirty = true; }
        else if (A.chipScroll == A.scroll && A.selActive && CheckCollisionPointRec(m, A.chipR)) { copySel(); clearSel(); }
        else if (m.y >= A.viewH) { A.seeking = true; seekBook(m.x / A.W); }
        else { A.pressLink = linkAt(m); A.pressPos = m; startSelection(m, now); }
    }
    if (!A.book && A.panel != P_NONE && pressed && !onBar && CheckCollisionPointRec(m, A.pRect)) { A.click = true; }

    if (down && moved) {
        if (A.seeking && A.book) seekBook(m.x / A.W);
        if (A.selecting) {
            Pos p = hitPos(m, 2);
            if (valid(p) && !(p == A.selB)) { A.selB = p; A.selActive = !(A.selA == A.selB); A.dirty = true; }
        }
    }
    if (A.panel == P_TOC && A.book && moved) {
        int i = tocRowAt(m);
        if (i >= 0 && i != A.tocSel) { A.tocSel = i; A.dirty = true; }
    }
    if (released) {
        A.fDrag = 0;
        if (A.pressLink >= 0) {  // a click, not a drag: follow the link
            int l = A.pressLink;
            A.pressLink = -1;
            if (!A.selActive && !A.linkOn && std::fabs(m.x - A.pressPos.x) < 6 && std::fabs(m.y - A.pressPos.y) < 6) defer([l] { followLink(l); });
        }
        if (A.active) A.dirty = true;
        A.active = 0;
        A.seeking = false;
        if (A.selecting) {
            A.selecting = false;
            if (A.selActive) { A.chipScroll = A.scroll; A.chipPos = m; }
            else clearSel();
            A.dirty = true;
        }
    }
    if (moved) {
        bool live = A.book && A.panel == P_NONE && !onBar && !A.linkOn && !A.resetOn && m.y < A.viewH;
        bool ot = live && valid(hitPos(m, 0));
        int ol = live ? linkAt(m) : -1;
        if (ot != A.overText || ol != A.overLink) A.dirty = true;  // cursor changes show on the next frame
        A.overText = ot;
        A.overLink = ol;
    }
}
}  // namespace app
