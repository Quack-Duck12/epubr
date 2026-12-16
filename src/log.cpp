#include "log.h"
#include <atomic>
#include <csignal>
#include <deque>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include "pathutil.h"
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
std::atomic<int> g_opSeq{0};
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
#ifdef _WIN32
    g_home = pu::getenvUtf8("USERPROFILE");
#else
    g_home = pu::getenvUtf8("HOME");
#endif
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
    std::tm tmv{};
#ifdef _WIN32
    localtime_s(&tmv, &t);
#else
    localtime_r(&t, &tmv);
#endif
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
Op::Op(const std::string& name, const std::string& detail, bool routine) : id_(++g_opSeq), name_(name), t0_(std::chrono::steady_clock::now()), routine_(routine) {
    elog::debug(line("start" + (detail.empty() ? std::string() : ": " + detail)));
}
std::string Op::line(const std::string& m) const { return "#" + std::to_string(id_) + " " + name_ + " " + m; }
void Op::debug(const std::string& m) const { elog::debug("#" + std::to_string(id_) + " " + m); }
void Op::info(const std::string& m) const { elog::info("#" + std::to_string(id_) + " " + m); }
void Op::warn(const std::string& m) const { elog::warn("#" + std::to_string(id_) + " " + m); }
void Op::error(const std::string& m) const { elog::error("#" + std::to_string(id_) + " " + m); }
void Op::done(const std::string& detail) {
    if (ended_) return;
    ended_ = true;
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count();
    std::string m = line("done in " + std::to_string(ms) + " ms" + (detail.empty() ? std::string() : ": " + detail));
    if (routine_) elog::debug(m); else elog::info(m);
}
void Op::fail(const std::string& reason, const std::string& outcome) {
    if (ended_) return;
    ended_ = true;
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count();
    elog::error(line("failed after " + std::to_string(ms) + " ms: " + reason + (outcome.empty() ? std::string() : " [" + outcome + "]")));
}
Op::~Op() {
    if (!ended_) elog::warn(line("ended without a result (a code path did not report done or fail)"));
}

// ---------------------------------------------------------------- crash report
static void writeCrash(const std::string& what) {
    write("ERROR", "CRASH: " + what + " | last steps: " + crumbs());
}
#ifdef _WIN32
static LONG WINAPI crashFilter(EXCEPTION_POINTERS* ep) {
    char b[64];
    std::string m = "Windows exception ";
    if (ep && ep->ExceptionRecord) {
        snprintf(b, sizeof b, "0x%08lX", (unsigned long)ep->ExceptionRecord->ExceptionCode);
        m += b;
        if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
            ULONG_PTR kind = ep->ExceptionRecord->ExceptionInformation[0];
            snprintf(b, sizeof b, "0x%llX", (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
            m += std::string(" (access violation: ") + (kind == 0 ? "reading" : kind == 1 ? "writing" : "executing") + " address " + b + ")";
        }
        void* addr = ep->ExceptionRecord->ExceptionAddress;
        HMODULE mod = nullptr;
        char name[MAX_PATH] = "";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &mod) && mod) {
            GetModuleFileNameA(mod, name, MAX_PATH);
            snprintf(b, sizeof b, "+0x%llX", (unsigned long long)((char*)addr - (char*)mod));
            std::string n = name;
            size_t sl = n.find_last_of("\\/");
            m += " at " + (sl == std::string::npos ? n : n.substr(sl + 1)) + b;
        }
    }
    writeCrash(m);
    return EXCEPTION_CONTINUE_SEARCH;   // Windows then ends the program as usual
}
void installCrashReport() { SetUnhandledExceptionFilter(crashFilter); }
#else
static void crashSignal(int sig) {
    const char* n = sig == SIGSEGV ? "SIGSEGV (invalid memory access)" : sig == SIGABRT ? "SIGABRT (abort)" : sig == SIGFPE ? "SIGFPE (arithmetic error)" :
                    sig == SIGILL ? "SIGILL (illegal instruction)" : "signal";
    writeCrash(std::string("signal ") + std::to_string(sig) + " " + n);
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
void installCrashReport() {
    for (int sig : {SIGSEGV, SIGABRT, SIGFPE, SIGILL}) std::signal(sig, crashSignal);
#ifdef SIGBUS
    std::signal(SIGBUS, crashSignal);
#endif
}
#endif

void clear() {
    if (g_path.empty()) return;
    Guard lock;
    std::ofstream out(pu::toPath(g_path), std::ios::trunc | std::ios::binary);
}

}  // namespace elog
