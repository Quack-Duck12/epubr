#include "covers.h"
#include <algorithm>
#include <cstdlib>
#include <deque>
#include <unordered_set>
#include "epub.h"
#include "imgdecode.h"
#include "pathutil.h"
#include "tinycthread.h"

namespace covers {
namespace {


// Area-averaging shrink of RGBA pixels (colour weighted by alpha so transparent edges do not bleed). Returns malloc'ed pixels.
unsigned char* shrink(const unsigned char* src, int sw, int sh, int dw, int dh) {
    unsigned char* dst = (unsigned char*)std::malloc((size_t)dw * dh * 4);
    if (!dst) return nullptr;
    for (int y = 0; y < dh; ++y) {
        int y0 = (int)((long long)y * sh / dh), y1 = std::max(y0 + 1, (int)(((long long)(y + 1) * sh + dh - 1) / dh));
        y1 = std::min(y1, sh);
        for (int x = 0; x < dw; ++x) {
            int x0 = (int)((long long)x * sw / dw), x1 = std::max(x0 + 1, (int)(((long long)(x + 1) * sw + dw - 1) / dw));
            x1 = std::min(x1, sw);
            unsigned long long r = 0, g = 0, b = 0, a = 0, n = 0;
            for (int yy = y0; yy < y1; ++yy) {
                const unsigned char* p = src + ((size_t)yy * sw + x0) * 4;
                for (int xx = x0; xx < x1; ++xx, p += 4) {
                    unsigned al = p[3];
                    r += p[0] * al; g += p[1] * al; b += p[2] * al; a += al; ++n;
                }
            }
            unsigned char* o = dst + ((size_t)y * dw + x) * 4;
            if (a == 0) { o[0] = o[1] = o[2] = o[3] = 0; continue; }
            o[0] = (unsigned char)(r / a); o[1] = (unsigned char)(g / a); o[2] = (unsigned char)(b / a);
            o[3] = (unsigned char)(a / n);
        }
    }
    return dst;
}

// ---------------------------------------------------------------- the pool
struct Pool {
    mtx_t mu;
    cnd_t cv;
    bool inited = false, quit = false;
    std::vector<thrd_t> threads;
    std::deque<std::pair<std::string, std::string>> queue;   // (path, title), most urgent first
    std::unordered_set<std::string> active;                  // running, or finished and not yet taken by poll()
    std::deque<Result> done;
    int running = 0;
};
Pool& P() { static Pool p; return p; }

int workerMain(void*) {
    Pool& p = P();
    for (;;) {
        std::pair<std::string, std::string> job;
        mtx_lock(&p.mu);
        while (!p.quit && p.queue.empty()) cnd_wait(&p.cv, &p.mu);
        if (p.quit) { mtx_unlock(&p.mu); return 0; }
        job = std::move(p.queue.front());
        p.queue.pop_front();
        p.active.insert(job.first);
        ++p.running;
        mtx_unlock(&p.mu);

        Result r;
        try { build(job.first, job.second, r); }
        catch (...) {   // a damaged book must never take the program down: it just gets a generated cover
            if (r.pixels) { std::free(r.pixels); r.pixels = nullptr; }
            r.path = job.first;
            r.warnings.emplace_back("coverexc:" + pu::key(job.first), "Reading the cover of \"" + job.second + "\" failed with an exception [a generated cover is shown]");
        }

        mtx_lock(&p.mu);
        --p.running;
        p.done.push_back(std::move(r));
        mtx_unlock(&p.mu);
    }
}

}  // namespace

void build(const std::string& path, const std::string& title, Result& out) {
    out = Result();
    out.path = path;
    const std::string k = pu::key(path);
    Epub ep;
    std::string err;
    if (!ep.load(path.c_str(), err, true)) {
        out.warnings.emplace_back("coverload:" + k, "Cannot read \"" + title + "\" (" + path + ") for its cover: " + err + " [the card shows a generated cover]");
        return;
    }
    out.opened = true;
    out.authors = ep.authors;
    out.series = ep.series;
    out.seriesNo = ep.seriesNo;
    if (ep.coverPath.empty()) return;
    std::string d;
    if (!ep.read(ep.coverPath, d) || d.empty()) {
        out.warnings.emplace_back("covermiss:" + k, "Cover \"" + ep.coverPath + "\" named by \"" + title + "\" is missing or empty in the archive: a generated cover is shown");
        return;
    }
    DecodedImage im;
    std::string why;
    if (!decodeImage((const unsigned char*)d.data(), d.size(), im, why)) {
        out.warnings.emplace_back("coverdec:" + k, "Cover \"" + ep.coverPath + "\" of \"" + title + "\" (" + std::to_string(d.size()) + " bytes) could not be decoded: " + why + " [a generated cover is shown]");
        return;
    }
    if (im.height > MAX_HEIGHT) {
        int nw = std::max(1, (int)((long long)im.width * MAX_HEIGHT / im.height));
        unsigned char* small = shrink(im.pixels, im.width, im.height, nw, MAX_HEIGHT);
        std::free(im.pixels);
        if (!small) { out.warnings.emplace_back("covermem:" + k, "Cover of \"" + title + "\" could not be shrunk (out of memory): a generated cover is shown"); return; }
        im.pixels = small; im.width = nw; im.height = MAX_HEIGHT;
    }
    out.pixels = im.pixels;
    out.width = im.width;
    out.height = im.height;
}

void start(int threads) {
    Pool& p = P();
    if (p.inited) return;
    mtx_init(&p.mu, mtx_plain);
    cnd_init(&p.cv);
    p.inited = true;
    p.quit = false;
    for (int i = 0; i < std::max(1, threads); ++i) {
        thrd_t t;
        if (thrd_create(&t, workerMain, nullptr) == thrd_success) p.threads.push_back(t);
    }
}

void stop() {
    Pool& p = P();
    if (!p.inited) return;
    mtx_lock(&p.mu);
    p.quit = true;
    p.queue.clear();
    cnd_broadcast(&p.cv);
    mtx_unlock(&p.mu);
    for (auto& t : p.threads) thrd_join(t, nullptr);
    p.threads.clear();
    for (auto& r : p.done) std::free(r.pixels);
    p.done.clear();
    p.active.clear();
    cnd_destroy(&p.cv);
    mtx_destroy(&p.mu);
    p.inited = false;
}

void want(const std::vector<std::pair<std::string, std::string>>& list) {
    Pool& p = P();
    if (!p.inited) return;
    mtx_lock(&p.mu);
    p.queue.clear();
    std::unordered_set<std::string> seen;
    for (auto& w : list) {
        if (p.active.count(w.first) || !seen.insert(w.first).second) continue;
        p.queue.push_back(w);
    }
    if (!p.queue.empty()) cnd_broadcast(&p.cv);
    mtx_unlock(&p.mu);
}

bool poll(Result& out) {
    Pool& p = P();
    if (!p.inited) return false;
    mtx_lock(&p.mu);
    bool got = !p.done.empty();
    if (got) {
        out = std::move(p.done.front());
        p.done.pop_front();
        p.active.erase(out.path);
    }
    mtx_unlock(&p.mu);
    return got;
}

int busy() {
    Pool& p = P();
    if (!p.inited) return 0;
    mtx_lock(&p.mu);
    int n = (int)p.queue.size() + p.running + (int)p.done.size();
    mtx_unlock(&p.mu);
    return n;
}

}  // namespace covers
