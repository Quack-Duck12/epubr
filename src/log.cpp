#include "log.h"
#include <ctime>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include "pathutil.h"

namespace fs = std::filesystem;

namespace elog {
namespace {
std::string g_path;
std::unordered_set<std::string> g_once;
const long long MAX_BYTES = 512 * 1024;
std::string g_home, g_homeLower;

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
    std::ofstream out(pu::toPath(g_path), std::ios::app | std::ios::binary);
    if (out) out << ts << " [" << level << "] " << line << "\n";
}

bool warnOnce(const std::string& key, const std::string& msg) {
    if (!g_once.insert(key).second) return false;
    warn(msg);
    return true;
}

void clear() {
    if (g_path.empty()) return;
    std::ofstream out(pu::toPath(g_path), std::ios::trunc | std::ios::binary);
}

}  // namespace elog
