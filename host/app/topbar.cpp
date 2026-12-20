#include "app.h"

namespace app {


// ---------------------------------------------------------------- render: top bar
void drawGear(float cx, float cy, float r, Color c, Color hole) {
    for (int i = 0; i < 4; ++i) DrawRectanglePro(Rectangle{cx, cy, r * 0.5f, r * 2.0f}, Vector2{r * 0.25f, r}, i * 45.0f, c);
    DrawCircleV(Vector2{cx, cy}, r * 0.78f, c);
    DrawCircleV(Vector2{cx, cy}, r * 0.34f, hole);
}

void drawBar() {
    if (A.barT < 0.01f) return;
    const Theme& t = TH();
    float u = A.uiPx, bh = barH();
    float e = A.barT * A.barT * (3 - 2 * A.barT), oy = -(1 - e) * bh;
    DrawRectangleGradientV(0, (int)(bh + oy), A.W, (int)(u * 0.8f), Color{0, 0, 0, (unsigned char)(34 * e)}, Color{0, 0, 0, 0});
    fill(0, oy, A.W, bh, al(t.panel, 250));
    fill(0, oy + bh - std::max(1.0f, A.dpi), A.W, std::max(1.0f, A.dpi), al(t.dim, 60));
    float bhB = u * 2.0f, by = oy + (bh - bhB) / 2, gap = u * 0.15f, padX = u * 0.9f;
    struct It { const char* s; Panel p; };
    std::vector<It> Ls, Rs;
    if (A.book) {
        Ls = {{"Library", P_LIB}, {"Contents", P_TOC}, {"Go to", P_GOTO}, {"Find", P_FIND}};
        Rs = {{"View", P_VIEW}, {"Text", P_TEXT}, {"Info", P_INFO}, {"", P_SET}, {"?", P_HELP}};
    } else {
        Ls = {{"Library", P_LIB}};
        Rs = {{"View", P_VIEW}, {"Text", P_TEXT}, {"", P_SET}, {"?", P_HELP}};
    }
    float x = u * 0.8f;
    for (auto& it : Ls) {
        float w = textW(it.s, 0, A.uiPx) + padX * 2;
        A.anchor[it.p] = x + w / 2;
        if (btn(Rectangle{x, by, w, bhB}, it.s, A.panel == it.p)) togglePanel(it.p);
        x += w + gap;
    }
    float leftEnd = x, xr = A.W - u * 0.8f;
    for (size_t i = Rs.size(); i-- > 0;) {
        auto& it = Rs[i];
        bool sq = it.p == P_HELP || it.p == P_SET;
        float w = sq ? bhB : textW(it.s, 0, A.uiPx) + padX * 2;
        xr -= w;
        A.anchor[it.p] = xr + w / 2;
        if (btn(Rectangle{xr, by, w, bhB}, it.s, A.panel == it.p)) togglePanel(it.p);
        if (it.p == P_SET) drawGear(xr + w / 2, by + bhB / 2, u * 0.62f, A.panel == it.p ? t.accent : t.fg, A.panel == it.p ? al(t.panel, 255) : t.panel);
        xr -= gap;
    }
    A.anchor[P_HELP] = A.W / 2.0f;
    if (A.book) {
        float av = xr - leftEnd - u * 3;
        if (av > u * 8) labelC(fit(A.book->title, av, 0, A.uiPx), (leftEnd + xr) / 2, by, bhB, 0, A.uiPx, al(t.dim, 230));
    }
}
}  // namespace app
