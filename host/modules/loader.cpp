// Finds, loads and checks the modules. This file and the platform modules are the only places with operating-system
// specific code: loading a library needs the OS before the platform module exists.
#include "modules.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <set>

#include "epubr/module_support.h"
#include "log.h"
#include "platform.h"

#ifdef EPUBR_STATIC_MODULES
extern "C" {
#ifdef _WIN32
const EpubrModuleInfo* epubr_static_entry_platform_win(const EpubrHostApi*);
#else
const EpubrModuleInfo* epubr_static_entry_platform_linux(const EpubrHostApi*);
#endif
const EpubrModuleInfo* epubr_static_entry_platform_null(const EpubrHostApi*);
const EpubrModuleInfo* epubr_static_entry_store_sqlite(const EpubrHostApi*);
const EpubrModuleInfo* epubr_static_entry_format_epub(const EpubrHostApi*);
const EpubrModuleInfo* epubr_static_entry_layout_basic(const EpubrHostApi*);
const EpubrModuleInfo* epubr_static_entry_search_ecosia(const EpubrHostApi*);
const EpubrModuleInfo* epubr_static_entry_search_wiktionary(const EpubrHostApi*);
}
#endif
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(EPUBR_STATIC_MODULES)
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

namespace {

#ifndef EPUBR_APP_VERSION
#define EPUBR_APP_VERSION EPUBR_VERSION
#endif

std::vector<modules::Info> g_list;
const EpubrPlatformApi* g_platform = nullptr;
const EpubrStoreApi* g_store = nullptr;
const EpubrLayoutApi* g_layout = nullptr;
std::vector<const EpubrFormatApi*> g_formats;
std::vector<const EpubrSearchApi*> g_search;
std::map<std::string, std::string> g_settings;
std::string g_folder, g_userFolder;
bool g_ok = false;

// ---------------------------------------------------------------- what modules may call
const char* levelName(int l) { return l <= EPUBR_LOG_DEBUG ? "DEBUG" : l == EPUBR_LOG_INFO ? "INFO " : l == EPUBR_LOG_WARN ? "WARN " : "ERROR"; }
void hostLog(int level, const char* msg) {
    if (level <= EPUBR_LOG_DEBUG) elog::debug(msg ? msg : "");
    else elog::write(levelName(level), msg ? msg : "");
}
int hostLogOnce(int level, const char* key, const char* msg) {
    std::string k = key ? key : "", m = msg ? msg : "";
    if (level <= EPUBR_LOG_DEBUG) return elog::debugOnce(k, m);
    if (level == EPUBR_LOG_INFO) return elog::warnOnce(k, m) ? 1 : 0;   // informational once-only lines are rare; reuse the once set
    return level == EPUBR_LOG_WARN ? elog::warnOnce(k, m) : elog::errorOnce(k, m);
}
void hostCrumb(const char* s) { elog::crumb(s ? s : ""); }
int hostDebug() { return elog::debugOn() ? 1 : 0; }
int hostSetting(const char* key, char* out, size_t cap) {
    auto it = g_settings.find(key ? key : "");
    if (it == g_settings.end()) return -1;
    if (out && cap) { size_t n = std::min(it->second.size(), cap - 1); memcpy(out, it->second.data(), n); out[n] = 0; }
    return (int)it->second.size();
}

EpubrHostApi g_host = {sizeof(EpubrHostApi), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, EPUBR_APP_VERSION, hostLog, hostLogOnce, hostCrumb, hostDebug, hostSetting, nullptr};

// ---------------------------------------------------------------- the operating-system part of loading
#ifndef EPUBR_STATIC_MODULES
std::string loaderExeDir() {
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) return "";
    return fs::path(std::wstring(buf, n)).parent_path().u8string();
#else
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return ec ? std::string() : p.parent_path().string();
#endif
}

const char* LIB_EXT =
#ifdef _WIN32
    ".dll";
#else
    ".so";
#endif

// Returns the entry function or null with a reason.
EpubrEntryFn openLibrary(const std::string& path, std::string& why) {
#ifdef _WIN32
    std::wstring w = fs::u8path(path).wstring();
    HMODULE h = LoadLibraryExW(w.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR);
    if (!h && GetLastError() == ERROR_INVALID_PARAMETER) h = LoadLibraryW(w.c_str());   // an older Windows without the restricted search flags
    if (!h) { why = "LoadLibrary failed, error " + std::to_string((unsigned long)GetLastError()); return nullptr; }
    EpubrEntryFn f = (EpubrEntryFn)GetProcAddress(h, EPUBR_ENTRY_SYMBOL);
    if (!f) { why = "no " EPUBR_ENTRY_SYMBOL " in the library (not an epubr module)"; FreeLibrary(h); return nullptr; }
    return f;
#else
    void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!h) { const char* e = dlerror(); why = e ? e : "dlopen failed"; return nullptr; }
    EpubrEntryFn f = (EpubrEntryFn)dlsym(h, EPUBR_ENTRY_SYMBOL);
    if (!f) { why = "no " EPUBR_ENTRY_SYMBOL " in the library (not an epubr module)"; dlclose(h); return nullptr; }
    return f;
#endif
}
#endif


// Checks a descriptor and registers its interface. userFolder: only low-risk kinds are accepted there.
bool registerModule(const EpubrModuleInfo* mi, const std::string& path, bool isStatic, bool userFolder, std::string& why) {
    if (!mi || mi->struct_size < 48 || !mi->name || !mi->kind || !mi->api) { why = "invalid module descriptor"; return false; }
    if (mi->abi_major != EPUBR_ABI_MAJOR) { why = "built for module interface " + std::to_string(mi->abi_major) + ", this program uses " + std::to_string(EPUBR_ABI_MAJOR); return false; }
    std::string kind = mi->kind;
    if (userFolder && kind != EPUBR_KIND_SEARCH && kind != EPUBR_KIND_FORMAT) { why = "a user folder may only hold search and format modules"; return false; }
    for (auto& m : g_list) if (m.name == mi->name) { why = "a module with this name is already loaded"; return false; }
    if (kind == EPUBR_KIND_PLATFORM) { if (g_platform) { why = "a platform module is already loaded"; return false; } g_platform = (const EpubrPlatformApi*)mi->api; g_host.platform = g_platform; }
    else if (kind == EPUBR_KIND_STORE) { if (g_store) { why = "a store module is already loaded"; return false; } g_store = (const EpubrStoreApi*)mi->api; }
    else if (kind == EPUBR_KIND_LAYOUT) { if (g_layout) { why = "a layout module is already loaded"; return false; } g_layout = (const EpubrLayoutApi*)mi->api; }
    else if (kind == EPUBR_KIND_FORMAT) g_formats.push_back((const EpubrFormatApi*)mi->api);
    else if (kind == EPUBR_KIND_SEARCH) g_search.push_back((const EpubrSearchApi*)mi->api);
    else { why = "unknown module kind \"" + kind + "\""; return false; }
    modules::Info i;
    i.name = mi->name; i.kind = kind; i.build = mi->build ? mi->build : ""; i.path = path; i.version = mi->module_version;
    i.isStatic = isStatic; i.userFolder = userFolder; i.info = mi;
    g_list.push_back(i);
    return true;
}

#ifndef EPUBR_STATIC_MODULES
std::vector<std::string> pending;   // lines for the log, written once the log is open
void note(const std::string& line) {
    if (elog::path().empty()) pending.push_back(line);
    else elog::info(line);
}
void noteWarn(const std::string& line) {
    if (elog::path().empty()) pending.push_back("WARN: " + line);
    else elog::warn(line);
}
#endif

}  // namespace

const EpubrPlatformApi* epubr_platform() { return g_platform; }
extern "C" void epubr_module_init(const EpubrHostApi*) {}   // the program itself and built-in modules need no HostApi pointer
extern "C" const EpubrHostApi* epubr_host(void) { return &g_host; }

namespace modules {

#ifdef EPUBR_STATIC_MODULES
bool loadPlatform(std::string& fatal) {
    g_folder = "(built in)";
    std::string why;
    const char* want = getenv("EPUBR_PLATFORM");
    const EpubrModuleInfo* mi;
    if (want && std::string(want) == "null") mi = epubr_static_entry_platform_null(&g_host);
    else
#ifdef _WIN32
        mi = epubr_static_entry_platform_win(&g_host);
#else
        mi = epubr_static_entry_platform_linux(&g_host);
#endif
    if (!registerModule(mi, "(built in)", true, false, why)) { fatal = "The platform module could not be used: " + why; return false; }
    return true;
}
bool loadRest(std::string& fatal) {
    const EpubrModuleInfo* (*entries[])(const EpubrHostApi*) = {epubr_static_entry_store_sqlite, epubr_static_entry_format_epub, epubr_static_entry_layout_basic, epubr_static_entry_search_ecosia, epubr_static_entry_search_wiktionary};
    for (auto e : entries) {
        std::string why;
        const EpubrModuleInfo* mi = e(&g_host);
        if (!registerModule(mi, "(built in)", true, false, why)) { fatal = "A built-in module could not be used: " + why; return false; }
    }
    g_ok = true;
    return true;
}
#else
namespace {
// Loads every epubr_*.dll / .so of a folder (in name order) that passes `accept`; a failing module is skipped and logged.
void loadFolder(const std::string& dir, bool userFolder, const std::function<bool(const std::string&)>& accept, int& loaded) {
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(dir), ec)) return;
    std::vector<std::string> files;
    for (fs::directory_iterator it(fs::u8path(dir), ec), end; !ec && it != end; it.increment(ec)) {
        std::string n = it->path().filename().u8string();
        if (n.rfind("epubr_", 0) == 0 && n.size() > strlen(LIB_EXT) && n.compare(n.size() - strlen(LIB_EXT), std::string::npos, LIB_EXT) == 0 && accept(n)) files.push_back(it->path().u8string());
    }
    std::sort(files.begin(), files.end());
    for (auto& f : files) {
        std::string why;
        EpubrEntryFn entry = openLibrary(f, why);
        const EpubrModuleInfo* mi = entry ? entry(&g_host) : nullptr;
        if (!entry || !registerModule(mi, f, false, userFolder, why)) { noteWarn("Module " + fs::u8path(f).filename().u8string() + " was not loaded: " + why); continue; }
        ++loaded;
    }
}
}  // namespace

bool loadPlatform(std::string& fatal) {
#ifdef _WIN32
    SetDllDirectoryW(L"");   // never look for a module's dependencies in the current directory
#endif
    std::string base = loaderExeDir();
    const char* over = getenv("EPUBR_MODULE_DIR");
    g_folder = over && *over ? over : (base.empty() ? "modules" : base + "/modules");
    const char* want = getenv("EPUBR_PLATFORM");   // "null" selects the test platform module
#ifdef _WIN32
    const char* os = "win";
#else
    const char* os = "linux";
#endif
    std::string prefix = std::string("epubr_platform_") + (want && *want ? want : os);
    int n = 0;
    loadFolder(g_folder, false, [&](const std::string& f) { return f.rfind(prefix, 0) == 0; }, n);
    if (!g_platform) {
        fatal = "epubr cannot start: the platform module (epubr_platform_*" + std::string(LIB_EXT) + ") was not found or could not be loaded in\n" + g_folder +
                "\n\nReinstall epubr, or restore the modules folder next to the program.";
        for (auto& p : pending) fatal += "\n" + p;
        return false;
    }
    return true;
}

bool loadRest(std::string& fatal) {
    int n = 0;
    loadFolder(g_folder, false, [](const std::string& f) { return f.rfind("epubr_platform_", 0) != 0; }, n);
    // The user's own folder (search providers and book formats only). Off unless the marker file exists or EPUBR_USER_MODULES=1.
    std::string cfg = plat::configDir();
    const char* um = getenv("EPUBR_USER_MODULES");
    bool allow = (um && std::string(um) == "1") || (!cfg.empty() && fs::exists(fs::u8path(cfg + "/allow_user_modules")));
    if (allow && !cfg.empty()) {
        g_userFolder = cfg + "/modules";
        int u = 0;
        loadFolder(g_userFolder, true, [](const std::string&) { return true; }, u);
        if (u) note("User modules folder enabled: " + g_userFolder + " (" + std::to_string(u) + " module(s))");
    }
    std::vector<std::string> missing;
    if (!g_store) missing.push_back("store (epubr_store_*" + std::string(LIB_EXT) + ")");
    if (g_formats.empty()) missing.push_back("book format (epubr_format_*" + std::string(LIB_EXT) + ")");
    if (!g_layout) missing.push_back("layout (epubr_layout_*" + std::string(LIB_EXT) + ")");
    if (!missing.empty()) {
        fatal = "epubr cannot start: required modules are missing or could not be loaded from\n" + g_folder + "\n";
        for (auto& m : missing) fatal += "\n  - " + m;
        fatal += "\n\nReinstall epubr, or restore the modules folder next to the program. The log (epubr.log) says why a module was refused.";
        return false;
    }
    g_ok = true;
    return true;
}
#endif

void showFatal(const std::string& text) {
    fprintf(stderr, "%s\n", text.c_str());
#ifdef _WIN32
    MessageBoxW(nullptr, fs::u8path(text).wstring().c_str(), L"epubr", MB_OK | MB_ICONERROR);
#else
    if (getenv("DISPLAY") || getenv("WAYLAND_DISPLAY")) {
        std::string cmd = "zenity --error --title=epubr --no-markup --text='";
        for (char c : text) { if (c == '\'') cmd += "'\\''"; else cmd += c; }
        cmd += "' >/dev/null 2>&1 || kdialog --error '";
        for (char c : text) { if (c == '\'') cmd += "'\\''"; else cmd += c; }
        cmd += "' >/dev/null 2>&1";
        if (system(cmd.c_str()) != 0) {}
    }
#endif
}

void shutdown() {
    for (auto it = g_list.rbegin(); it != g_list.rend(); ++it) if (it->info && it->info->shutdown) it->info->shutdown();
}

bool ready() { return g_ok; }
const EpubrPlatformApi* platform() { return g_platform; }
const EpubrStoreApi* store() { return g_store; }
const EpubrLayoutApi* layout() { return g_layout; }
const std::vector<const EpubrFormatApi*>& formats() { return g_formats; }
const EpubrFormatApi* formatFor(const std::string& path) {
    std::string low = path;
    for (auto& c : low) c = (char)std::tolower((unsigned char)c);
    for (auto f : g_formats) {
        std::string exts = f->extensions ? f->extensions : "";
        size_t i = 0;
        while (i < exts.size()) {
            size_t j = exts.find(' ', i);
            if (j == std::string::npos) j = exts.size();
            std::string e = exts.substr(i, j - i);
            if (!e.empty() && low.size() >= e.size() && low.compare(low.size() - e.size(), e.size(), e) == 0) return f;
            i = j + 1;
        }
    }
    return nullptr;
}
const std::vector<const EpubrSearchApi*>& searchProviders() { return g_search; }
const EpubrSearchApi* search() {
    std::string want = setting("search.provider");
    for (auto s : g_search) if (!want.empty() && want == s->id) return s;
    return g_search.empty() ? nullptr : g_search.front();
}
void setSetting(const std::string& key, const std::string& value) { g_settings[key] = value; }
std::string setting(const std::string& key) { auto it = g_settings.find(key); return it == g_settings.end() ? std::string() : it->second; }
const std::vector<Info>& list() { return g_list; }
std::string folder() { return g_folder; }

std::string describe() {
    std::string s = "epubr " + std::string(EPUBR_APP_VERSION) + ", module interface " + std::to_string(EPUBR_ABI_MAJOR) + "." + std::to_string(EPUBR_ABI_MINOR) + "\nmodules: " + g_folder + "\n";
    for (auto& m : g_list)
        s += "  " + m.kind + "  " + m.name + "  v" + std::to_string(m.version) + "  build " + m.build + (m.isStatic ? "  (built in)" : "  " + m.path) + (m.userFolder ? "  [user folder]" : "") + "\n";
    return s;
}

}  // namespace modules
