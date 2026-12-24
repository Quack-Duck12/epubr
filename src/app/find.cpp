#include "app.h"

namespace app {


// ---------------------------------------------------------------- find
Pos offToPos(size_t off, bool isEnd) {
    auto& wo = A.tmap.woff;
    size_t o = isEnd && off > 0 ? off - 1 : off;
    int w = (int)(std::upper_bound(wo.begin(), wo.end(), (uint32_t)o) - wo.begin()) - 1;
    if (w < 0) w = 0;
    int c = (int)(isEnd ? off - wo[w] : o - wo[w]);
    c = std::clamp(c, 0, (int)A.lay.words[w].len);
    return Pos{w, c};
}

void showMatch(int i) {
    if (i < 0 || i >= (int)A.matches.size()) return;
    int li = A.tmap.wline[A.matches[i].a.w];
    float y = A.lay.lines[li].y;
    if (dualOn()) {
        int p = pageIndexOf(y), L = pageIndexOf(A.scroll);
        if (p != L && p != L + 1) setLeft(p & ~1);
        return;
    }
    if (y > A.scroll + A.bodyPx && y < A.scroll + A.viewH - A.bodyPx * 3) return;
    A.target = std::clamp(y - A.viewH * 0.33f, 0.0f, A.maxScroll);
    A.dirty = true;
}

void runFind(bool jump) {
    A.matches.clear();
    A.curMatch = -1;
    A.dirty = true;
    if (!A.book || A.findQ.empty() || A.lay.words.empty()) return;
    ensureMap();
    std::string hay = A.tmap.txt, q = A.findQ;
    for (char& c : hay) { if (c == '\n') c = ' '; else if ((unsigned char)c < 128) c = (char)tolower((unsigned char)c); }
    for (char& c : q) if ((unsigned char)c < 128) c = (char)tolower((unsigned char)c);
    size_t pos = 0;
    while ((pos = hay.find(q, pos)) != std::string::npos) {
        A.matches.push_back(Range{offToPos(pos, false), offToPos(pos + q.size(), true)});
        pos += q.size();
        if (A.matches.size() > 20000) break;
    }
    if (A.matches.empty()) return;
    int cur = 0;
    for (size_t i = 0; i < A.matches.size(); ++i)
        if (A.lay.lines[A.tmap.wline[A.matches[i].a.w]].y >= A.scroll - 1) { cur = (int)i; break; }
    A.curMatch = cur;
    if (jump) showMatch(cur);
}

void stepMatch(int dir) {
    int n = (int)A.matches.size();
    if (!n) return;
    A.curMatch = (A.curMatch + dir + n) % n;
    showMatch(A.curMatch);
    A.dirty = true;
}
}  // namespace app
