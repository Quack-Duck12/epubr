// V14 rendering tests (needs a GL context, e.g. Xvfb): the whole chain for embedded fonts, from the archive to the face
// a drawn word uses. Includes a book built like "The Alpha's Pen Pal": Adobe-obfuscated CinzelRegular / YoungSerifRegular.
#include <cstdio>
#include <filesystem>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include "raylib.h"
#include "bookfonts.h"
#include "fontlib.h"
#include "imgdecode.h"
#include "shapes.h"
#include "winscale.h"
#include "layout.h"
#include "log.h"
#include "testmods.h"
#include "testos.h"

static int fails = 0, passes = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("  FAIL: %s\n", msg); ++fails; } else { printf("  ok:   %s\n", msg); ++passes; } } while (0)
static std::string logText() { std::ifstream f(elog::path(), std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static bool logHas(const std::string& s) { return logText().find(s) != std::string::npos; }

struct Book { std::unique_ptr<Epub> epub; std::vector<Chapter> chs; std::vector<Layout> lays; };
static bool g_on = true, g_sys = false, g_pack = false;

static bool open(Fonts& F, const std::string& path, Book& b) {
    b = Book{};
    for (const char* k : {"bookfont:", "bookfont-idle:", "fontfb:", "extfam:", "extfont:", "uid-"}) elog::clearOnce(k);   // what openBook does: each book reports afresh
    b.epub = std::make_unique<Epub>();
    std::string err;
    if (!b.epub->load(path.c_str(), err)) { printf("load failed: %s\n", err.c_str()); return false; }
    F.clearBookFonts();
    auto css = makeCssCache();
    int n = 0;
    for (auto& sp : b.epub->spine) {
        std::string html; b.epub->read(sp, html);
        DocEnv env;
        Epub* e = b.epub.get();
        env.read = [e](const std::string& p, std::string& out) { return e->read(p, out); };
        env.css = css.get();
        bookfonts::attach(env, e, F, &g_on, &g_sys, &g_pack);
        Chapter ch; size_t sl = sp.rfind('/');
        parseChapter(html, sl == std::string::npos ? "" : sp.substr(0, sl), ch, env);
        bookfonts::noteChapter(F, ch, ++n, sp);
        Layout L; LayoutIn in{600, 20, 1.5f, 800, 2.0f, 10, 10, 0, true};
        layoutChapter(F, ch, in, nullptr, L);
        b.chs.push_back(std::move(ch)); b.lays.push_back(std::move(L));
    }
    return true;
}
static int famOfFirst(const Chapter& c, Block::Kind k) { for (auto& b : c.blocks) if (b.kind == k && !b.runs.empty()) return b.runs[0].fam; return -1; }
static unsigned long long frameHash(Fonts& F, const Layout& L) {
    BeginDrawing(); ClearBackground(WHITE);
    for (auto& ln : L.lines) { if (ln.kind != 0) continue;
        for (uint32_t i = ln.w0; i < ln.w0 + ln.n; ++i) { const Word& w = L.words[i]; F.draw(L.pool.data() + w.off, w.len, 20 + w.x, ln.base, w.style, w.px, BLACK, w.fam); } }
    F.flush(); Image im = LoadImageFromScreen(); EndDrawing();
    unsigned long long h = 1469598103934665603ull; unsigned char* d = (unsigned char*)im.data;
    for (size_t i = 0; i < (size_t)im.width * im.height * 4; ++i) { h ^= d[i]; h *= 1099511628211ull; }
    UnloadImage(im); return h;
}

int main() {
    testInitModules();
    std::filesystem::remove_all((testTmp() + "/epubr-v14-render-log"));   // a stale log from an earlier run would hide failures
    std::filesystem::create_directories((testTmp() + "/epubr-v14-render-log"));
    elog::init((testTmp() + "/epubr-v14-render-log"));
    elog::setDebug(true);
    SetTraceLogLevel(LOG_NONE);
    InitWindow(700, 900, "v14");
    Fonts F; std::string err;
    if (!F.init(err)) { printf("init: %s\n", err.c_str()); return 2; }

    printf("[1] an Alpha's-Pen-Pal-style book: Adobe fonts, CSS names both\n");
    Book a;
    CHECK(open(F, "generated/books/fonts-adobe-obfuscated.epub", a), "book opens");
    int cin = F.bookFamily("cinzelregular"), yng = F.bookFamily("youngserifregular");
    CHECK(cin > 0 && yng > 0 && cin != yng, "CinzelRegular and YoungSerifRegular are both registered (the duplicate @font-face counts once)");
    CHECK(F.bookFamilyCount() == 2 && F.bookFaceCount() == 2, "exactly 2 families / 2 faces");
    CHECK(famOfFirst(a.chs[0], Block::Heading) == cin, "the heading's text run is tied to CinzelRegular by its CSS font-family");
    CHECK(famOfFirst(a.chs[0], Block::Para) == yng, "the paragraph's text run is tied to YoungSerifRegular by its CSS font-family");
    bool wordsCarry = false;
    for (auto& w : a.lays[0].words) if (w.fam == yng) wordsCarry = true;
    CHECK(wordsCarry, "laid-out words carry the family, so drawing uses it");
    int uc = F.pickFaceUidForTest(cin, 0), uy = F.pickFaceUidForTest(yng, 0);
    CHECK(uc >= 8 && uy >= 8 && uc != uy, "the face picked for each family is an embedded face (uid >= 8), and they differ");
    unsigned long long withFonts = frameHash(F, a.lays[0]);
    g_on = false;
    Book off; open(F, "generated/books/fonts-adobe-obfuscated.epub", off);
    unsigned long long without = frameHash(F, off.lays[0]);
    g_on = true;
    CHECK(withFonts != without, "the drawn pixels differ from the reader's default font: the embedded fonts are really used");
    CHECK(famOfFirst(off.chs[0], Block::Para) == 0 && F.bookFamilyCount() == 0, "with 'Use the book's fonts' off nothing is loaded and runs keep the default");
    open(F, "generated/books/fonts-adobe-obfuscated.epub", a);
    CHECK(logHas("Text uses the embedded font \"cinzelregular\"") && logHas("Text uses the embedded font \"youngserifregular\""), "log: first use of each embedded font while rendering");
    bookfonts::summarize(F);
    CHECK(logHas("Embedded font \"cinzelregular\": requested by CSS") && !logHas("loaded fine but no style"), "log: summary says both fonts were used");

    printf("[2] the same book as published: fonts load, nothing names them\n");
    Book u;
    CHECK(open(F, "generated/books/fonts-embedded-but-unused.epub", u), "book opens");
    CHECK(F.bookFamilyCount() == 2, "both fonts are decoded and registered");
    CHECK(famOfFirst(u.chs[0], Block::Para) == 0 && famOfFirst(u.chs[0], Block::Heading) == 0, "every run keeps the reader's font, as the CSS asks (font-family: inherit)");
    CHECK(logHas("none of chapter 1's text uses them") && logHas("that is how the book is styled, not a loading problem"), "log: says exactly why the default font is shown");
    bookfonts::summarize(F);
    CHECK(logHas("loaded fine but no style in the chapters read uses it"), "log: a summary line at book close for each declared-but-unused font");
    CHECK(!logHas("[WARN ] Embedded font"), "and it is INFO, not WARN: a font the book never names is how the book is styled, not a problem");

    printf("[3] font-family: inherit must keep the parent's embedded font\n");
    {
        Epub* e = a.epub.get();
        open(F, "generated/books/fonts-adobe-obfuscated.epub", a);
        std::string html = "<html><head><style>.a{font-family:YoungSerifRegular} .b{font-family:inherit} .c{font-family:initial}</style></head><body>"
                           "<div class='a'><p class='b'>inherits</p><p class='c'>resets</p><p>plain child</p></div></body></html>";
        auto css = makeCssCache(); DocEnv env;
        env.read = [e](const std::string& p, std::string& out) { return e->read(p, out); };
        env.css = css.get();
        bookfonts::attach(env, e, F, &g_on, &g_sys, &g_pack);
        Chapter ch; parseChapter(html, "", ch, env);
        int y = F.bookFamily("youngserifregular");
        CHECK(ch.blocks.size() == 3 && ch.blocks[0].runs[0].fam == y, "inherit: the paragraph keeps the embedded family of its parent");
        CHECK(ch.blocks[1].runs[0].fam == 0, "initial: back to the reader's font");
        CHECK(ch.blocks[2].runs[0].fam == y, "no declaration: inherited as usual");
    }

    printf("[4] failures leave a trace and the reader falls back to its own font\n");
    {
        Book m; open(F, "generated/books/fonts-file-missing.epub", m);
        CHECK(famOfFirst(m.chs[0], Block::Heading) == 0 && famOfFirst(m.chs[0], Block::Para) == F.bookFamily("youngserifregular") && F.bookFamily("youngserifregular") > 0, "missing Cinzel file: headings use the default, paragraphs still use the font that exists");
        CHECK(logHas("Embedded font \"cinzelregular\" not used") && logHas("not in the book"), "log: WARN names the family and the reason");
        Book d; open(F, "generated/books/fonts-drm-encrypted.epub", d);
        CHECK(F.bookFamilyCount() == 0 && famOfFirst(d.chs[0], Block::Para) == 0, "DRM fonts: none registered, default font used");
        CHECK(logHas("encrypted (DRM)"), "log: the failure says DRM");
        Book k; open(F, "generated/books/fonts-wrong-key.epub", k);
        CHECK(F.bookFamilyCount() == 0, "wrong key: nothing registered");
        CHECK(logHas("could not be restored") && logHas("produced a valid font header"), "log: the restore stage is named as the one that failed");
        CHECK(logHas("asks for font-family"), "log: the CSS font-family that fell back to the default is reported");
    }

    printf("[5] CJK and damaged UTF-8 text never reads past the end of its buffer\n");
    {
        // exact-size heap buffers, so a decoder that reads one byte too many is caught when this is built with AddressSanitizer
        const std::string name = "_OceanofPDF.com_\xE8\xAF\xBB\xE3\x80\x8A\xE5\xB0\x9A\xE4\xB9\xA6\xE8\xAF\x91\xE6\xB3\xA8\xE3\x80\x8B\xE4\xB9\xA6\xE5\x90\x8E_Chinese_Edition_-_\xE5\x88\x98\xE5\xBB\xB7\xE6\xAD\xA6.epub";
        int bad = 0, cuts = 0;
        for (size_t from = 0; from <= name.size(); ++from)
            for (size_t len = 0; from + len <= name.size(); len += 1) {
                std::vector<char> buf(name.begin() + from, name.begin() + from + len);   // may start or end inside a character
                const char* p2 = buf.empty() ? "" : buf.data();
                float w = F.measure(p2, (int)buf.size(), 0, 20, 0);
                if (!(w >= 0)) ++bad;
                ++cuts;
            }
        CHECK(cuts > 1000 && bad == 0, "measuring every slice of a Chinese file name, cut inside characters too, is safe");
        BeginDrawing(); ClearBackground(WHITE);
        for (size_t len = 0; len <= name.size(); ++len) { std::vector<char> buf(name.begin(), name.begin() + len); F.draw(buf.empty() ? "" : buf.data(), (int)buf.size(), 10, 40, 0, 20, BLACK, 0); }
        const char junk[] = "\xFF\xFE\xC0\x80\xE0\x80\x80\xF4\x90\x80\x80\xED\xA0\x80\xF8\x88\x80\x80\x80";
        std::vector<char> jb(junk, junk + sizeof junk - 1);
        F.draw(jb.data(), (int)jb.size(), 10, 80, 0, 20, BLACK, 0);
        F.flush(); EndDrawing();
        CHECK(true, "drawing every prefix of it and a block of invalid UTF-8 completed");
    }

    printf("[6] the log stays readable and says what it means\n");
    {
        Book b; open(F, "generated/books/fonts-adobe-obfuscated.epub", b);
        Epub* e = b.epub.get();
        std::string para;
        for (int i = 0; i < 60; ++i) para += "<p style=\"font-family:'Bembo Std', serif\">paragraph " + std::to_string(i) + "</p>";
        auto parse = [&](const std::string& body, Chapter& ch) {
            auto css = makeCssCache(); DocEnv env;
            env.read = [e](const std::string& p, std::string& out) { return e->read(p, out); };
            env.css = css.get();
            bookfonts::attach(env, e, F, &g_on, &g_sys, &g_pack);
            parseChapter("<html><body>" + body + "</body></html>", "", ch, env);
        };
        Chapter c1; parse(para, c1);
        std::string lg = logText(), key = "CSS font-family \"bembo std\": no embedded font";
        size_t n = 0, pos = 0;
        while ((pos = lg.find(key, pos)) != std::string::npos) { ++n; pos += key.size(); }
        CHECK(n == 1, "60 paragraphs naming a font nobody has produce ONE debug line, not 60");

        g_pack = true;
        fontlib::setPackedFolders({"../../assets/fonts"});
        Chapter c2; parse("<p style=\"font-family:'Comic Sans MS'\">stand-in</p><p style=\"font-family:'Comic Relief'\">exact</p>", c2);
        bookfonts::noteChapter(F, c2, 99, "x.html");
        CHECK(logHas("[WARN ] Font \"comic sans ms\" is not embedded in the book and not available as such: using \"comic relief\""), "a substitute font is a WARN (a fallback), and names what stands in");
        CHECK(logHas("[INFO ] Font \"comic relief\" is not embedded in the book: using the epubr folder font of that name"), "the exact font found outside the book is an INFO (the feature working)");
        CHECK(logHas("Text uses the epubr folder font \"comic sans ms\"") && !logHas("Text uses the embedded font \"comic sans ms\""), "a font from epubr's folders is not called embedded");
        bookfonts::summarize(F);
        CHECK(logHas("Epubr folder font \"comic relief\"") , "the close-of-book summary uses the same words");
        g_pack = false;
    }

    printf("[7] drawing that must not depend on the raylib version\n");
    {
        auto px = [&](Image& im, int x, int y) { Color c = GetImageColor(im, x, y); return (int)c.r + c.g + c.b; };   // 0 black .. 765 white
        BeginDrawing(); ClearBackground(WHITE);
        rrl(Rectangle{100, 100, 200, 60}, 8, 1, BLACK);        // an outline around this rectangle
        rr(Rectangle{100, 200, 200, 60}, 8, BLACK);            // a filled one
        rrl(Rectangle{400, 100, 200, 60}, 8, 3, BLACK);        // a thicker outline
        F.flush(); Image im = LoadImageFromScreen(); EndDrawing();
        CHECK(px(im, 99, 130) < 200 && px(im, 98, 130) > 700 && px(im, 101, 130) > 700, "outline: the 1 px line is just OUTSIDE the rectangle (x = 99), as with raylib 5.x");
        CHECK(px(im, 200, 99) < 200 && px(im, 200, 98) > 700 && px(im, 200, 101) > 700, "outline: same at the top edge");
        CHECK(px(im, 300, 130) < 200 && px(im, 299, 130) > 700, "outline: and at the right edge (x = 300), so the rectangle is surrounded, not shrunk");
        CHECK(px(im, 397, 130) < 200 && px(im, 398, 130) < 200 && px(im, 399, 130) < 200 && px(im, 396, 130) > 700 && px(im, 400, 130) > 700, "a 3 px outline occupies exactly the 3 pixels outside the rectangle (x = 397..399)");
        CHECK(px(im, 200, 230) < 50 && px(im, 99, 230) > 700 && px(im, 301, 230) > 700, "filled: exactly the rectangle");
        UnloadImage(im);

        std::ifstream f("generated/pictures/photo.jpg", std::ios::binary); std::stringstream ss; ss << f.rdbuf(); std::string jpg = ss.str();
        DecodedImage d; std::string err;
        bool ok = decodeImage((const unsigned char*)jpg.data(), jpg.size(), d, err);
        Image gi{}; Texture2D t{};
        if (ok) { gi.data = d.pixels; gi.width = d.width; gi.height = d.height; gi.mipmaps = 1; gi.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8; t = LoadTextureFromImage(gi); }
        CHECK(ok && t.id != 0 && t.width == 240 && t.height == 160, "a JPEG decoded by the program becomes a texture, even when raylib itself was built without JPEG");
        if (t.id) UnloadTexture(t);
        if (ok) UnloadImage(gi);

        setenv("EPUBR_SCALE", "1.5", 1);
        CHECK(windowScale() == 1.5f, "EPUBR_SCALE overrides the display scale");
        unsetenv("EPUBR_SCALE");
    }

    printf("\n%d passed, %d failed\n", passes, fails);
    CloseWindow();
    return fails ? 1 : 0;
}
