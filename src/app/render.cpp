#include "app.h"

namespace app {


// ---------------------------------------------------------------- render
// ---- home screen scrolling: wheel, keys and the middle button all move hTarget; the frame loop eases hScroll to it
float homeMax() { return std::max(0.0f, A.hContentH - A.H); }
void homeScrollBy(float d) {
    A.hTarget = std::clamp(A.hTarget + d, 0.0f, homeMax());
    if (!A.smooth) A.hScroll = A.hTarget;
    A.dirty = true;
}

// Marker drawn where the middle button was pressed: a ring with arrows; the arrow on the side being scrolled lights up.
void drawMidMarker() {
    if (!A.midScroll) return;
    const Theme& t = TH();
    float u = A.uiPx, r = u * 1.5f, cx = A.midOrigin.x, cy = A.midOrigin.y;
    float dy = A.mouse.y - cy, dead = u * 0.8f;
    bool up = dy < -dead, dn = dy > dead;
    DrawCircleV(Vector2{cx, cy}, r, al(t.panel, 240));
    DrawCircleLines((int)cx, (int)cy, r, al(t.dim, 170));
    DrawCircleV(Vector2{cx, cy}, std::max(2.0f, u * 0.22f), al(t.dim, 200));
    tri(cx, cy - r * 0.55f, u * 0.42f, 0, up ? t.accent : al(t.dim, 190));
    tri(cx, cy + r * 0.55f, u * 0.42f, 2, dn ? t.accent : al(t.dim, 190));
}

void render() {
    const Theme& t = TH();
    A.hand = false;
    BeginDrawing();
    ClearBackground(t.bg);
    A.frame++;
    A.focusSet = false;
    bool ctxClick = A.ctxOn && A.click;   // a click while the right-click menu is open belongs to the menu alone
    if (ctxClick) A.click = false;
    if (A.book) drawContent();
    UiFamily ui;
    A.block = A.modalOn();
    if (A.book) drawFooter();
    else if (A.saved.empty()) drawEmpty();
    else { A.block = A.modalOn() || A.panel != P_NONE; drawHome(); A.block = A.modalOn(); }
    drawChip();
    if (A.panel == P_TOC && A.book) drawToc();
    drawBar();
    switch (A.panel) {
        case P_VIEW: panelView(); break;
        case P_TEXT: panelText(); break;
        case P_GOTO: if (A.book) panelGoto(); break;
        case P_FIND: if (A.book) panelFind(); break;
        case P_LIB: panelLib(); break;
        case P_INFO: if (A.book) panelInfo(); break;
        case P_HELP: panelHelp(); break;
        case P_SET: panelSettings(); break;
        default: break;
    }
    A.block = A.ctxOn;
    drawModal();
    A.block = false;
    if (ctxClick) A.click = true;
    drawCtxMenu();
    if (A.pressed && !A.focusSet && !A.editOn) A.focus = 0;  // click elsewhere leaves a text field
    drawToast();
    A.fonts.flush();
    drawMidMarker();
    if (!A.shotPath.empty()) {  // dev: export one frame and quit
        Image im = LoadImageFromScreen();
        ExportImage(im, A.shotPath.c_str());
        UnloadImage(im);
        A.running = false;
    }
    EndDrawing();
    A.click = false;
    A.pressed = false;
    A.rclick = false;
    A.clickRepeat = false;
}
}  // namespace app
