// Headless-ish harness (needs a GL context, e.g. Xvfb): the same parse -> layout -> draw path as the app, across books.
#include <cstdio>
#include <functional>
#include <memory>
#include "raylib.h"
#include "bookfonts.h"
#include "layout.h"
#include "log.h"
#include "../v14/testmods.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("  FAIL: %s\n", msg); ++fails; } else printf("  ok:   %s\n", msg); } while (0)

struct Opened { std::unique_ptr<Epub> book; std::vector<Chapter> chs; std::vector<Layout> lays; };
static bool g_on = true;

static bool openBook(Fonts& F, const char* path, Opened& o) {
    o = Opened{};
    o.book = std::make_unique<Epub>();
    std::string err;
    if (!o.book->load(path, err)) { printf("load failed %s: %s\n", path, err.c_str()); return false; }
    F.clearBookFonts();
    for (size_t i = 0; i < o.book->spine.size(); ++i) {
        DocEnv env;
        Epub* b = o.book.get();
        bookfonts::attach(env, b, F, &g_on);
        Chapter ch;
        std::string cerr;
        o.book->loadChapter((int)i, env, ch, cerr);     // the format module parses the chapter
        Layout L; LayoutIn in{600, 20, 1.5f, 800, 2.0f, 10, 10, true};
        layoutChapter(F, ch, in, nullptr, L);           // the layout module lays it out
        o.chs.push_back(std::move(ch)); o.lays.push_back(std::move(L));
    }
    return true;
}

static unsigned long long frameHash(Fonts& F, const Layout& L) {
    BeginDrawing();
    ClearBackground(WHITE);
    for (auto& ln : L.lines) {
        if (ln.kind != 0) continue;
        for (uint32_t i = ln.w0; i < ln.w0 + ln.n; ++i) {
            const Word& w = L.words[i];
            F.draw(L.pool.data() + w.off, w.len, 20 + w.x, ln.base, w.style, w.px, BLACK, w.fam);
        }
    }
    F.flush();
    Image im = LoadImageFromScreen();
    EndDrawing();
    unsigned long long h = 1469598103934665603ull;
    unsigned char* d = (unsigned char*)im.data;
    for (size_t i = 0; i < (size_t)im.width * im.height * 4; ++i) { h ^= d[i]; h *= 1099511628211ull; }
    UnloadImage(im);
    return h;
}

int main() {
    testInitModules();
    elog::init("/tmp/fonttest-log");
    SetTraceLogLevel(LOG_NONE);
    InitWindow(700, 900, "fonttest");
    Fonts F; std::string err;
    if (!F.init(err)) { printf("init: %s\n", err.c_str()); return 2; }
    const char* D = "generated/";
    auto P = [&](const char* n) { return std::string(D) + n + ".epub"; };

    Opened a, b, c;
    printf("[1] no embedded fonts\n");
    openBook(F, P("no-embedded-fonts").c_str(), a);
    CHECK(F.bookFamilyCount() == 0 && F.bookFaceCount() == 0, "no book families registered");

    printf("[2] one TTF\n");
    openBook(F, P("single-truetype-font").c_str(), a);
    CHECK(F.bookFamilyCount() == 1 && F.bookFaceCount() == 1, "1 family, 1 face");
    CHECK(F.bookFamily("alpha") == 1 && F.bookFamily("nope") == 0, "family lookup by lower-case name");
    unsigned long long h2 = frameHash(F, a.lays[0]);

    printf("[3] multiple families / faces\n");
    openBook(F, P("multiple-font-families").c_str(), b);
    printf("      families=%zu faces=%zu\n", F.bookFamilyCount(), F.bookFaceCount());
    CHECK(F.bookFamilyCount() == 6 && F.bookFamily("ghost") == 0, "alpha, beta, gamma two, epsilon, delta, zeta registered; the commented-out ghost is not");
    unsigned long long h3 = frameHash(F, b.lays[0]);
    int alpha = F.bookFamily("alpha");
    const char* s = "Hamburgefonstiv";
    float wReg = F.measure(s, 15, 0, 20, alpha), wBold = F.measure(s, 15, ST_BOLD, 20, alpha), wDef = F.measure(s, 15, 0, 20, 0);
    CHECK(wReg == 15 * F.adv(0, 20, 'm', alpha), "monospace Alpha: measure == sum of adv");
    CHECK(wReg != wDef, "embedded font measures differently from the reader font");
    CHECK(wReg == wBold, "FreeMono regular and bold have the same advance (separate faces, same metrics)");
    CHECK(F.pickFaceUidForTest(alpha, 0) != F.pickFaceUidForTest(alpha, 1) && F.pickFaceUidForTest(alpha, 2) != F.pickFaceUidForTest(alpha, 3), "four distinct faces for regular/bold/italic/bold-italic");

    printf("[4] switching books reuses face ids: rendering must not depend on history\n");
    openBook(F, P("single-truetype-font").c_str(), a);       // face uid 8 now = FreeMono regular
    openBook(F, P("woff-and-opentype-fonts").c_str(), c);     // uid 8.. = other fonts
    openBook(F, P("multiple-font-families").c_str(), b);        // and back
    unsigned long long h3b = frameHash(F, b.lays[0]);
    CHECK(h3 == h3b, "t3 draws pixel-identical after visiting t2 and t7");
    openBook(F, P("single-truetype-font").c_str(), a);
    CHECK(frameHash(F, a.lays[0]) == h2, "t2 draws pixel-identical after visiting t3");

    printf("[5] release on close\n");
    F.clearBookFonts();
    CHECK(F.bookFamilyCount() == 0 && F.bookFaceCount() == 0, "all embedded faces released");
    CHECK(F.measure(s, 15, 0, 20, alpha) == wDef, "stale family id falls back to the reader font (no crash)");

    printf("[6] 'Use the book's fonts' off\n");
    g_on = false;
    openBook(F, P("multiple-font-families").c_str(), b);
    CHECK(F.bookFamilyCount() == 0, "nothing loaded while disabled");
    bool anyFam = false; for (auto& w : b.lays[0].words) if (w.fam) anyFam = true;
    CHECK(!anyFam, "no run uses an embedded family");
    g_on = true;

    printf("[7] layout words carry the family; wrapping uses the same face as drawing\n");
    openBook(F, P("multiple-font-families").c_str(), b);
    int checked = 0, bad = 0;
    for (auto& ln : b.lays[0].lines) {
        if (ln.kind) continue;
        for (uint32_t i = ln.w0; i + 1 < ln.w0 + ln.n; ++i) {
            const Word& w = b.lays[0].words[i];
            float m = F.measure(b.lays[0].pool.data() + w.off, w.len, w.style & ~ST_UC, w.px, w.fam);
            if (!(w.style & ST_UC)) { ++checked; if (b.lays[0].words[i + 1].x + 0.01f < w.x + m) ++bad; }
        }
    }
    printf("      %d adjacent word pairs checked\n", checked);
    CHECK(checked > 50 && bad == 0, "no word overlaps its successor (measured with the face it is drawn with)");
    printf("[8] every other fixture, incl. malformed fonts\n");
    for (const char* n : {"idpf-obfuscated-fonts", "adobe-obfuscated-fonts", "broken-and-unsupported-fonts", "subset-font-missing-glyphs"}) {
        Opened o;
        bool ok = openBook(F, P(n).c_str(), o);
        if (ok) frameHash(F, o.lays[0]);
        printf("      %s: families=%zu faces=%zu\n", n, F.bookFamilyCount(), F.bookFaceCount());
        CHECK(ok, n);
    }
    CloseWindow();
    printf("%s (%d failure%s)\n", fails ? "FAILED" : "ALL PASSED", fails, fails == 1 ? "" : "s");
    return fails ? 1 : 0;
}
