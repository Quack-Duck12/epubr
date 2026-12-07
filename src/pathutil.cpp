#include "pathutil.h"
#include <chrono>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <system_error>
#include "log.h"
#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace fs = std::filesystem;

namespace pu {

bool validUtf8(const std::string& s) {
    const unsigned char* p = (const unsigned char*)s.data();
    size_t n = s.size(), i = 0;
    while (i < n) {
        unsigned char c = p[i];
        int len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        if (!len || i + len > n) return false;
        for (int k = 1; k < len; ++k) if ((p[i + k] & 0xC0) != 0x80) return false;
        if (len == 3 && c == 0xE0 && p[i + 1] < 0xA0) return false;   // overlong
        if (len == 3 && c == 0xED && p[i + 1] >= 0xA0) return false;   // surrogate
        if (len == 4 && c == 0xF0 && p[i + 1] < 0x90) return false;
        if (len == 4 && c == 0xF4 && p[i + 1] >= 0x90) return false;
        i += len;
    }
    return true;
}

#ifdef _WIN32
static std::wstring widen(const std::string& s, UINT cp, DWORD flags) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(cp, flags, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(cp, flags, s.data(), (int)s.size(), &w[0], n);
    return w;
}
static std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
#endif

std::string repair(const std::string& s) {
#ifdef _WIN32
    if (validUtf8(s)) return s;
    std::wstring w = widen(s, CP_ACP, 0);
    if (w.empty()) { elog::warn("Path is not valid UTF-8 and the ANSI conversion failed: " + escapeBytes(s)); return s; }
    return narrow(w);
#else
    return s;
#endif
}

fs::path toPath(const std::string& utf8) {
#ifdef _WIN32
    std::wstring w = widen(validUtf8(utf8) ? utf8 : repair(utf8), CP_UTF8, 0);
    return fs::path(w);
#else
    return fs::path(utf8);
#endif
}

std::string toUtf8(const fs::path& p) {
#ifdef _WIN32
    return narrow(p.wstring());
#else
    return p.string();
#endif
}

bool exists(const std::string& utf8, std::string* why) {
    std::error_code ec;
    bool ok = fs::exists(toPath(utf8), ec);
    if (why) {
        if (ec) *why = ec.message();
        else if (!ok) *why = "no such file";
    }
    return ok && !ec;
}

bool isDir(const std::string& utf8) {
    std::error_code ec;
    return fs::is_directory(toPath(utf8), ec) && !ec;
}

long long fileSize(const std::string& utf8) {
    std::error_code ec;
    auto n = fs::file_size(toPath(utf8), ec);
    return ec ? 0 : (long long)n;
}

bool fileStat(const std::string& utf8, long long& size, long long& mtimeSeconds) {
    std::error_code ec;
    fs::path p = toPath(utf8);
    if (!fs::is_regular_file(p, ec) || ec) return false;
    auto n = fs::file_size(p, ec);
    if (ec) return false;
    auto t = fs::last_write_time(p, ec);
    if (ec) return false;
    size = (long long)n;
    mtimeSeconds = (long long)std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count();
    return true;
}

std::string absolute(const std::string& utf8) {
    std::error_code ec;
    fs::path p = toPath(utf8);
#ifdef _WIN32
    fs::path a = fs::absolute(p, ec);
    if (ec) return utf8;
    return toUtf8(a.lexically_normal());
#else
    fs::path a = fs::weakly_canonical(p, ec);
    if (ec) { ec.clear(); a = fs::absolute(p, ec); if (ec) return utf8; a = a.lexically_normal(); }
    return toUtf8(a);
#endif
}

std::string key(const std::string& utf8) {
#ifdef _WIN32
    std::wstring w = widen(validUtf8(utf8) ? utf8 : repair(utf8), CP_UTF8, 0);
    for (auto& c : w) if (c == L'/') c = L'\\';
    if (!w.empty()) CharLowerBuffW(&w[0], (DWORD)w.size());
    return narrow(w);
#else
    return utf8;
#endif
}

bool hasEpubExt(const std::string& utf8) {
    size_t n = utf8.size();
    if (n < 5) return false;
    std::string e = utf8.substr(n - 5);
    for (auto& c : e) c = (char)std::tolower((unsigned char)c);
    return e == ".epub";
}

std::vector<std::string> scanEpubs(const std::string& dir, bool recursive, std::string* err, int* skipped) {
    std::vector<std::string> out;
    std::error_code ec;
    fs::path root = toPath(dir);
    if (skipped) *skipped = 0;
    auto take = [&](const fs::directory_entry& e) {
        std::error_code e2;
        if (!e.is_regular_file(e2)) return;
        std::string u = toUtf8(e.path());
        if (u.empty() && !e.path().empty()) { if (skipped) ++*skipped; elog::warn("Could not convert a file name to UTF-8 while scanning " + elog::scrub(dir)); return; }
        if (hasEpubExt(u)) out.push_back(u);
    };
    if (recursive) {
        fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        if (ec) { if (err) *err = ec.message(); return out; }
        for (; it != end; it.increment(ec)) {
            if (ec) { if (skipped) ++*skipped; elog::warn("Scan of " + elog::scrub(dir) + " stopped early: " + ec.message()); break; }
            take(*it);
        }
    } else {
        fs::directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
        if (ec) { if (err) *err = ec.message(); return out; }
        for (; it != end; it.increment(ec)) {
            if (ec) { if (skipped) ++*skipped; break; }
            take(*it);
        }
    }
    return out;
}

FILE* fopenRead(const std::string& utf8, std::string* why) {
    FILE* f = nullptr;
#ifdef _WIN32
    fs::path p = toPath(utf8);
    f = _wfopen(p.c_str(), L"rb");
    if (!f && why) *why = "error " + std::to_string(errno) + " (" + std::strerror(errno) + ")";
#else
    f = fopen(utf8.c_str(), "rb");
    if (!f && why) *why = std::string(std::strerror(errno));
#endif
    return f;
}

std::string getenvUtf8(const char* name) {
#ifdef _WIN32
    std::wstring wn = widen(name, CP_UTF8, 0);
    const wchar_t* v = _wgetenv(wn.c_str());
    return v ? narrow(v) : std::string();
#else
    const char* v = getenv(name);
    return v ? std::string(v) : std::string();
#endif
}

std::vector<std::string> commandLineArgs(int argc, char** argv, bool* converted) {
    std::vector<std::string> out;
    if (converted) *converted = false;
#ifdef _WIN32
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (w && n > 0) {
        for (int i = 0; i < n; ++i) out.push_back(narrow(std::wstring(w[i])));
        LocalFree(w);
        if (converted) *converted = true;
        return out;
    }
    if (w) LocalFree(w);
    elog::warn("Could not read the wide command line: file names with characters outside the ANSI code page may be damaged");
#endif
    for (int i = 0; i < argc; ++i) out.push_back(argv[i] ? argv[i] : "");
    return out;
}

std::string exeDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) return std::string();
    std::wstring w(buf, n);
    size_t sl = w.find_last_of(L"\\/");
    return narrow(sl == std::wstring::npos ? w : w.substr(0, sl));
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : toUtf8(p.parent_path());
#endif
}

std::string escapeBytes(const std::string& s) {
    std::string o;
    char b[8];
    for (unsigned char c : s) {
        if (c >= 0x20 && c < 0x7F) o += (char)c;
        else { snprintf(b, sizeof b, "\\x%02X", c); o += b; }
    }
    return o;
}

unsigned acpCodePage() {
#ifdef _WIN32
    return GetACP();
#else
    return 0;
#endif
}

}  // namespace pu
