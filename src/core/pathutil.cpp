#include "pathutil.h"
#include <chrono>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <system_error>
#include "log.h"
#include "platform.h"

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

std::string repair(const std::string& s) {
    return plat::text([&](char* o, size_t c) { return epubr_platform()->repair_path(s.c_str(), o, c); });
}

fs::path toPath(const std::string& utf8) {
    // u8path turns UTF-8 into the native form (wide characters on Windows, the same bytes elsewhere)
    return fs::u8path(validUtf8(utf8) ? utf8 : repair(utf8));
}

std::string toUtf8(const fs::path& p) { return p.u8string(); }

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
    return plat::text([&](char* o, size_t c) { return epubr_platform()->absolute_path(utf8.c_str(), o, c); });
}

std::string key(const std::string& utf8) {
    return plat::text([&](char* o, size_t c) { return epubr_platform()->path_key(utf8.c_str(), o, c); });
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
    char e[256] = "";
    FILE* f = (FILE*)epubr_platform()->fopen_read(utf8.c_str(), e, sizeof e);
    if (!f && why) *why = e;
    return f;
}

std::string getenvUtf8(const char* name) {
    return plat::text([&](char* o, size_t c) { return epubr_platform()->getenv_utf8(name, o, c); });
}

std::vector<std::string> commandLineArgs(int argc, char** argv, bool* converted) {
    std::vector<std::string> out;
    int wide = epubr_platform()->command_line(argc, argv, [](void* ud, const char* a) { ((std::vector<std::string>*)ud)->push_back(a); }, &out);
    if (converted) *converted = wide != 0;
    return out;
}

std::string exeDir() {
    return plat::text([&](char* o, size_t c) { return epubr_platform()->exe_dir(o, c); });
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

unsigned acpCodePage() { return epubr_platform()->code_page(); }

}  // namespace pu
