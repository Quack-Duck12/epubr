// Cover loading on background threads (covers.h): the result of one job, the broken books it must survive, the
// worker pool (everything comes back, a repeated request is one job, a list that is replaced drops what was queued, a
// clean stop), and the log written from several threads at once. Run it under -fsanitize=thread too.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <thread>
#include <set>
#include <map>
#include "covers.h"
#include "log.h"
#include "testmods.h"

namespace fs = std::filesystem;
static int fails = 0, passes = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("  FAIL: %s\n", msg); ++fails; } else { printf("  ok:   %s\n", msg); ++passes; } } while (0)

static double now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
static bool near(int a, int b, int tol) { return std::abs(a - b) <= tol; }
static bool hasWarn(const covers::Result& r, const char* prefix) {
    for (auto& w : r.warnings) if (w.first.rfind(prefix, 0) == 0) return true;
    return false;
}

int main(int argc, char** argv) {
    testInitModules();
    if (argc < 2) { printf("usage: test_covers <fixture dir>\n"); return 2; }
    std::string dir = argv[1];
    std::string logDir = (fs::temp_directory_path() / "epubr-covers-test").string();
    fs::remove_all(logDir); fs::create_directories(logDir);
    elog::init(logDir);
    elog::setDebug(true);   // detailed logging makes every worker write many lines: the hardest case for the log
    auto P = [&](const char* n) { return dir + "/" + n; };

    printf("== one job\n");
    {
        covers::Result r;
        covers::build(P("big00.epub"), "Big 0", r);
        CHECK(r.opened && r.pixels, "opened, picture decoded");
        CHECK(r.height == 420 && r.width == 280, "1200x1800 JPEG shrunk to 280x420");
        CHECK(r.authors.size() == 1 && r.authors[0] == "Author of Big 0", "metadata read (author)");
        if (r.pixels) {
            const unsigned char* L = r.pixels + ((size_t)210 * r.width + 20) * 4;
            const unsigned char* R = r.pixels + ((size_t)210 * r.width + 260) * 4;
            CHECK(L[0] > 200 && L[2] < 60, "left half is still red");
            CHECK(R[2] > 200 && R[0] < 60, "right half is still blue");
            CHECK(L[3] == 255, "opaque stays opaque");
            std::free(r.pixels);
        }
        covers::build(P("big01.epub"), "Big 1", r);
        CHECK(r.pixels && r.height == 420, "a PNG cover works too");
        std::free(r.pixels);
        covers::build(P("small.epub"), "Small", r);
        CHECK(r.pixels && r.width == 200 && r.height == 300, "a small cover is not enlarged or changed");
        std::free(r.pixels);
    }
    printf("== broken books\n");
    {
        covers::Result r;
        covers::build(P("nocover.epub"), "No cover", r);
        CHECK(r.opened && !r.pixels && r.warnings.empty(), "no cover: opened, no picture, nothing to complain about");
        covers::build(P("corrupt.epub"), "Corrupt", r);
        CHECK(r.opened && !r.pixels && hasWarn(r, "coverdec:"), "corrupt picture: no pixels and a decode warning");
        covers::build(P("missing.epub"), "Missing", r);
        CHECK(r.opened && !r.pixels && hasWarn(r, "covermiss:"), "cover named but absent from the archive: a warning");
        covers::build(P("notazip.epub"), "Not a zip", r);
        CHECK(!r.opened && !r.pixels && hasWarn(r, "coverload:"), "not an EPUB: a load warning");
        covers::build(P("does-not-exist.epub"), "Gone", r);
        CHECK(!r.opened && !r.pixels && hasWarn(r, "coverload:"), "file gone: a load warning");
    }

    printf("== pool: everything comes back\n");
    std::vector<std::pair<std::string, std::string>> all;
    for (int i = 0; i < 24; ++i) { char b[32]; snprintf(b, sizeof b, "big%02d.epub", i); all.emplace_back(P(b), b); }
    all.emplace_back(P("nocover.epub"), "nocover");
    all.emplace_back(P("corrupt.epub"), "corrupt");
    all.emplace_back(P("notazip.epub"), "notazip");
    covers::start(3);
    {
        covers::want(all);
        std::map<std::string, covers::Result> got;
        double t0 = now();
        while (got.size() < all.size() && now() - t0 < 30) {
            covers::Result r;
            if (covers::poll(r)) { std::string k = r.path; got[k] = std::move(r); }
            else std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        CHECK(got.size() == all.size(), "all 27 books were answered");
        int pics = 0;
        bool allTall = true;
        for (auto& kv : got) if (kv.second.pixels) { ++pics; if (kv.second.height != 420) allTall = false; std::free(kv.second.pixels); }
        CHECK(allTall, "each picture is 420 tall");
        CHECK(pics == 24, "24 pictures, 3 books without one");
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        CHECK(covers::busy() == 0, "nothing left in flight");
        covers::Result extra;
        CHECK(!covers::poll(extra), "no duplicate results");
    }

    printf("== pool: a repeated request is one job\n");
    {
        std::vector<std::pair<std::string, std::string>> twice{all[0], all[0], all[0]};
        covers::want(twice);
        covers::want(twice);   // again, while it may be running
        int n = 0; double t0 = now();
        while (now() - t0 < 1.0) { covers::Result r; if (covers::poll(r)) { ++n; std::free(r.pixels); } else std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        CHECK(n == 1, "asked for three times, twice over: prepared once");
    }

    printf("== pool: a replaced list drops what was queued\n");
    {
        covers::want(all);
        covers::want({});   // scrolled away before most had started
        int n = 0; double t0 = now();
        while (now() - t0 < 1.5) { covers::Result r; if (covers::poll(r)) { ++n; std::free(r.pixels); } else std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        char m[96]; snprintf(m, sizeof m, "only the jobs already running finished (%d of 27)", n);
        CHECK(n <= 6, m);
        covers::want(std::vector<std::pair<std::string, std::string>>{all[5]});
        n = 0; t0 = now();
        while (now() - t0 < 1.0) { covers::Result r; if (covers::poll(r)) { ++n; std::free(r.pixels); } else std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        CHECK(n == 1, "a book that was dropped can be asked for again");
    }

    printf("== pool: stop with work pending\n");
    {
        covers::want(all);
        double t0 = now();
        covers::stop();
        CHECK(now() - t0 < 10, "stop returns promptly and joins the threads");
        covers::Result r;
        CHECK(!covers::poll(r) && covers::busy() == 0, "nothing is handed out after stop");
        covers::start(2);
        covers::want(std::vector<std::pair<std::string, std::string>>{all[1]});
        int n = 0; t0 = now();
        while (now() - t0 < 2.0 && n == 0) { covers::Result q; if (covers::poll(q)) { ++n; std::free(q.pixels); } else std::this_thread::sleep_for(std::chrono::milliseconds(2)); }
        CHECK(n == 1, "the pool can be started again");
        covers::stop();
    }

    printf("== log written by several threads\n");
    {
        std::ifstream f(elog::path());
        std::string line; int lines = 0, bad = 0;
        while (std::getline(f, line)) {
            ++lines;
            // every line: "YYYY-MM-DD HH:MM:SS [LEVEL] ..."
            if (line.size() < 28 || line[4] != '-' || line[10] != ' ' || line[19] != ' ' || line[20] != '[') ++bad;
        }
        char m[96]; snprintf(m, sizeof m, "%d log lines, all whole (%d damaged)", lines, bad);
        CHECK(lines > 100 && bad == 0, m);
    }
    printf("\n%d passed, %d failed\n", passes, fails);
    return fails ? 1 : 0;
}
