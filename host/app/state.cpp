#include "app.h"

namespace app {

bool valid(const Pos& p) { return p.w >= 0; }
bool operator==(const Pos& a, const Pos& b) { return a.w == b.w && a.c == b.c; }
bool operator<(const Pos& a, const Pos& b) { return a.w < b.w || (a.w == b.w && a.c < b.c); }

const Theme& TH() { return THEMES[std::clamp(A.theme, 0, (int)THEMES.size() - 1)]; }
Color al(Color c, int a) { c.a = (unsigned char)a; return c; }
void defer(std::function<void()> f) { A.deferred = std::move(f); A.dirty = true; }
void markSave() { A.saveFlag = true; }
float barH() { return A.uiPx * 2.8f; }
bool dualOn() { return (A.dualMode == 1 || (A.dualMode == 2 && A.full)) && A.W >= A.bodyPx * 36; }
int pageIndexOf(float y) {
    auto& v = A.pageTops;
    if (v.empty()) return 0;
    int i = (int)(std::upper_bound(v.begin(), v.end(), y + 0.5f) - v.begin()) - 1;
    return std::clamp(i, 0, (int)v.size() - 1);
}
void setLeft(int idx) {
    if (A.pageTops.empty()) return;
    idx = std::clamp(idx, 0, (int)A.pageTops.size() - 1);
    A.scroll = A.target = A.pageTops[idx];
    A.dirty = true;
}

void toast(const std::string& s) { A.toastMsg = s; A.toastUntil = GetTime() + 1.9; A.dirty = true; }
}  // namespace app
