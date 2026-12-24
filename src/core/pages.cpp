#include "pages.h"
#include <algorithm>
#include <cmath>

namespace pages {

int chapterPages(double archiveBytes) {
    if (!(archiveBytes > 0)) return 1;
    return std::max(1, (int)std::ceil(archiveBytes / PAGE_BYTES));
}

Model build(const std::vector<double>& bytes) {
    Model m;
    for (double b : bytes) {
        m.before.push_back(m.total);
        int n = chapterPages(b);
        m.per.push_back(n);
        m.total += n;
    }
    return m;
}

int total(const std::vector<double>& bytes) { return (int)build(bytes).total; }

Where at(const Model& m, int chapter0, double frac) {
    Where w;
    if (m.empty()) return w;
    int c = std::clamp(chapter0, 0, (int)m.per.size() - 1);
    double f = std::clamp(frac, 0.0, 1.0);
    int n = m.per[c];
    int inChap = 1 + (int)std::lround(f * (n - 1));          // page 1 at the start of the chapter, page n at its end
    w.page = (int)std::min<long long>(m.total, m.before[c] + std::clamp(inChap, 1, n));
    w.totalPages = (int)m.total;
    w.chapter = c + 1;
    w.totalChapters = (int)m.per.size();
    w.fraction = m.total > 0 ? (m.before[c] + f * n) / (double)m.total : 0;
    return w;
}

Spot seek(const Model& m, double bookFraction) {
    Spot s;
    if (m.empty() || m.total <= 0) return s;
    double t = std::clamp(bookFraction, 0.0, 1.0) * (double)m.total;
    int c = (int)(std::upper_bound(m.before.begin(), m.before.end(), (long long)std::floor(t)) - m.before.begin()) - 1;
    c = std::clamp(c, 0, (int)m.per.size() - 1);
    s.chapter0 = c;
    s.frac = std::clamp((t - (double)m.before[c]) / (double)m.per[c], 0.0, 1.0);
    return s;
}

}  // namespace pages
