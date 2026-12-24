#include "app.h"

namespace app {


// ---------------------------------------------------------------- bookmarks
void addMark() {
    if (!A.book) return;
    float frac = A.lay.height > 0 ? A.scroll / A.lay.height : 0;
    for (auto& m : A.marks)
        if (samePath(m.path, A.bookPath) && m.chap == A.chap && std::fabs(m.frac - frac) < 0.02f) { toast("Already bookmarked here"); return; }
    char buf[32];
    snprintf(buf, sizeof buf, "  p.%d", curPage());
    A.marks.insert(A.marks.begin(), Mark{A.bookPath, A.chap, frac, chapterTitle() + buf, curPage()});
    saveState();
    toast("Bookmark saved");
}
}  // namespace app
