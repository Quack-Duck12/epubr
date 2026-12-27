// The operating-system specific part of finding the installation: needed before the platform module exists.
#include "locations.h"

#include <cstdlib>
#include <filesystem>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace loc {
namespace {
std::string env(const char* name) {
#ifdef _WIN32
    std::wstring w;
    for (const char* p = name; *p; ++p) w += (wchar_t)*p;
    const wchar_t* v = _wgetenv(w.c_str());
    return v ? fs::path(std::wstring(v)).u8string() : std::string();
#else
    const char* v = getenv(name);
    return v ? v : "";
#endif
}
void add(std::vector<Dir>& out, const std::string& path, const char* origin) {
    if (path.empty()) return;
    for (auto& d : out) if (d.path == path) return;
    out.push_back({path, origin});
}
}  // namespace

std::string exeDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) return "";
    return fs::path(std::wstring(buf, n)).parent_path().u8string();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);   // resolves a symlink such as /usr/bin/epubr to the real file
    return ec ? std::string() : p.parent_path().string();
#endif
}

std::string userDataDir() {
#ifdef _WIN32
    std::string b = env("LOCALAPPDATA");
    return b.empty() ? b : b + "/epubr";
#else
    std::string x = env("XDG_DATA_HOME"), h = env("HOME");
    if (!x.empty()) return x + "/epubr";
    return h.empty() ? std::string() : h + "/.local/share/epubr";
#endif
}

std::vector<std::string> systemDirs() {
    std::vector<std::string> v;
#ifdef _WIN32
    std::string p = env("ProgramFiles");
    if (p.empty()) p = "C:/Program Files";
    v.push_back(p + "/epubr");
#else
    v.push_back("/usr/local/share/epubr");
    v.push_back("/usr/share/epubr");
#endif
    return v;
}

std::vector<Dir> moduleDirs() {
    std::vector<Dir> out;
    add(out, env("EPUBR_MODULE_DIR"), "override");
    std::string e = exeDir();
    // each install has two folders: the program folder (core libraries) and its modules/ (optional ones)
    add(out, e.empty() ? std::string(".") : e, "local");
    add(out, e.empty() ? std::string("modules") : e + "/modules", "local");
    std::string u = userDataDir();
    if (!u.empty()) { add(out, u, "user"); add(out, u + "/modules", "user"); }
    for (auto& s : systemDirs()) { add(out, s, "system"); add(out, s + "/modules", "system"); }
    return out;
}

std::vector<Dir> resourceDirs(const std::string& name) {
    std::vector<Dir> all;
    std::string o = env("EPUBR_RESOURCE_DIR");
    if (!o.empty()) add(all, o + "/" + name, "override");
    std::string e = exeDir();
    if (!e.empty()) {                                    // the layouts of an install and of a build tree
        add(all, e + "/" + name, "local");
        add(all, e + "/assets/" + name, "local");
        add(all, e + "/../assets/" + name, "local");
        fs::path ep = fs::u8path(e);                     // a debug build in <project>/build/debug
        if (ep.filename() == "debug" && ep.parent_path().filename() == "build") add(all, e + "/../../assets/" + name, "local");
    }
    std::error_code ec;
    add(all, (fs::current_path(ec) / "assets" / name).u8string(), "local");
    std::string u = userDataDir();
    if (!u.empty()) add(all, u + "/" + name, "user");
    for (auto& s : systemDirs()) add(all, s + "/" + name, "system");
    std::vector<Dir> out;
    for (auto& d : all) if (fs::is_directory(fs::u8path(d.path), ec)) out.push_back(d);
    return out;
}

}  // namespace loc
