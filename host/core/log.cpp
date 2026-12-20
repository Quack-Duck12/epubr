#include "log.h"
#include <atomic>
#include <deque>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include "pathutil.h"
#include "platform.h"
#include "tinycthread.h"

namespace fs = std::filesystem;

namespace elog {
namespace {
std::string g_path;
std::unordered_set<std::string> g_once;
const long long MAX_BYTES = 512 * 1024;
std::string g_home, g_homeLower;
// The log is used from the main thread and from the cover loading threads (covers.h). What is shared (the file, the
// once-only keys) is guarded by one mutex; the settings are atomic; the book context and the remembered steps belong to
// the thread that wrote them, so a worker's lines carry no book tag of the page being read and a crash report lists the
// steps of the thread that crashed.
std::atomic<bool> g_debug{false};
thread_local std::string g_ctx;
thread_local std::deque<std::string> g_crumbs;
const size_t MAX_CRUMBS = 24;

struct Mutex {
    mtx_t m;
    Mutex() { mtx_init(&m, mtx_plain | mtx_recursive); }   // recursive: a crash report may be written by a thread that holds it
};
Mutex& mutexOf() { static Mutex x; return x; }
struct Guard {
    Guard() { mtx_lock(&mutexOf().m); }
    ~Guard() { mtx_unlock(&mutexOf().m); }
    Guard(const Guard&) = delete;
    Guard& operator=(const Guard&) = delete;
};

std::string lower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
void findHome() {
    if (!g_home.empty()) return;
    g_home = plat::homeDir();
    while (g_home.size() > 1 && (g_home.back() == '/' || g_home.back() == '\\')) g_home.pop_back();
    if (g_home.size() < 4) g_home.clear();   // "/" or "C:" would scrub everything
    g_homeLower = lower(g_home);
}
}  // namespace

void init(const std::string& dir) {
    if (dir.empty()) return;
    std::error_code ec;
    fs::create_directories(pu::toPath(dir), ec);
    g_path = dir + "/epubr.log";
    fs::path p = pu::toPath(g_path);
    if (fs::exists(p, ec) && fs::file_size(p, ec) > MAX_BYTES) {   // keep one older log
        fs::path old = pu::toPath(dir + "/epubr.log.old");
        fs::remove(old, ec);
        fs::rename(p, old, ec);
    }
}

std::string path() { return g_path; }

std::string scrub(const std::string& text) {
    findHome();
    if (g_home.empty()) return text;
    std::string out;
    std::string low = lower(text);
    size_t i = 0;
    while (i < text.size()) {
        size_t j = low.find(g_homeLower, i);
        if (j == std::string::npos) { out.append(text, i, std::string::npos); break; }
        out.append(text, i, j - i);
        out += '~';
        i = j + g_home.size();
    }
    // also catch the other slash style of the same folder
    std::string alt = g_home;
    for (auto& c : alt) c = c == '\\' ? '/' : (c == '/' ? '\\' : c);
    if (alt != g_home) {
        std::string altLow = lower(alt), o2, l2 = lower(out);
        size_t a = 0;
        while (a < out.size()) {
            size_t b = l2.find(altLow, a);
            if (b == std::string::npos) { o2.append(out, a, std::string::npos); break; }
            o2.append(out, a, b - a);
            o2 += '~';
            a = b + alt.size();
        }
        out = o2;
    }
    return out;
}

void write(const char* level, const std::string& msg) {
    if (g_path.empty()) return;
    char ts[32];
    std::time_t t = std::time(nullptr);
    std::tm tmv = plat::localTm((long long)t);
    std::strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S", &tmv);
    std::string line = scrub(msg);
    for (auto& c : line) if (c == '\n' || c == '\r') c = ' ';
    if (line.size() > 1500) line = line.substr(0, 1500) + "...";   // never let one message flood the file
    crumb(std::string(level) + " " + line);
    Guard lock;
    std::ofstream out(pu::toPath(g_path), std::ios::app | std::ios::binary);
    if (out) out << ts << " [" << level << "] " << (g_ctx.empty() ? std::string() : "[" + scrub(g_ctx) + "] ") << line << "\n";
}

void crumb(const std::string& step) {
    std::string t = step.size() > 200 ? step.substr(0, 200) + "..." : step;
    g_crumbs.push_back(t);
    while (g_crumbs.size() > MAX_CRUMBS) g_crumbs.pop_front();
}
std::string crumbs() {
    std::string o;
    for (auto& c : g_crumbs) o += (o.empty() ? "" : " > ") + c;
    return o.empty() ? std::string("(none)") : o;
}

void setDebug(bool on) { g_debug = on; }
bool debugOn() { return g_debug; }
void setContext(const std::string& tag) { g_ctx = tag; }

static bool firstTime(const std::string& key) {
    Guard lock;
    return g_once.insert(key).second;
}

bool warnOnce(const std::string& key, const std::string& msg) {
    if (!firstTime(key)) return false;
    warn(msg);
    return true;
}

bool errorOnce(const std::string& key, const std::string& msg) {
    if (!firstTime(key)) return false;
    error(msg);
    return true;
}

bool debugOnce(const std::string& key, const std::string& msg) {
    if (!g_debug) return false;
    if (!firstTime(key)) return false;
    debug(msg);
    return true;
}

void clearOnce(const std::string& prefix) {
    Guard lock;
    for (auto it = g_once.begin(); it != g_once.end();) it = it->compare(0, prefix.size(), prefix) == 0 ? g_once.erase(it) : std::next(it);
}

// ---------------------------------------------------------------- Op
// ---------------------------------------------------------------- crash report
static void writeCrash(const std::string& what) {
    write("ERROR", "CRASH: " + what + " | last steps: " + crumbs());
}
static void crashFromPlatform(const char* what) { writeCrash(what); }
void installCrashReport() { epubr_platform()->install_crash_handler(crashFromPlatform); }

void clear() {
    if (g_path.empty()) return;
    Guard lock;
    std::ofstream out(pu::toPath(g_path), std::ios::trunc | std::ios::binary);
}

}  // namespace elog
