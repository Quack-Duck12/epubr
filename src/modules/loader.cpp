// Finds, loads and checks the modules. This file, locations.cpp and the platform modules are the only places with
// operating-system specific code: loading a library needs the OS before the platform module exists.
//
// Lifecycle contract
//   * A module is "initialised" when its entry function returns a descriptor the loader accepts (it passed every check
//     below). Only then is it registered, and only registered modules are ever called afterwards.
//   * Modules are registered in a fixed order: the platform first, then the others sorted by name (static builds) or by file
//     name (shared builds), then the user plug-ins.
//   * shutdown() calls the optional shutdown function of every registered module in the reverse order of registration, once.
//     A module whose descriptor was refused is never shut down, and neither is one whose descriptor is too small to
//     contain the shutdown field.
//   * If start-up stops half way (a required module is missing) the program still calls shutdown(), so the modules that were
//     registered are shut down like in a normal exit.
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
#include "locations.h"
#include "log.h"
#include "platform.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif !defined(EPUBR_STATIC_MODULES)
#include <dlfcn.h>
#endif

namespace fs = std::filesystem;

#ifdef EPUBR_STATIC_MODULES
// Static build: modules register themselves when the program starts (EPUBR_MODULE_ENTRY), so there is no list to maintain.
namespace {
std::vector<std::pair<std::string, EpubrEntryFn>>& staticRegistry() {
    static std::vector<std::pair<std::string, EpubrEntryFn>> v;
    return v;
}
}  // namespace
extern "C" void epubr_register_static_module(const char* name, EpubrEntryFn entry) { staticRegistry().emplace_back(name, entry); }
#endif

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
std::string g_folder;
std::vector<std::string> g_notes;   // search order and refused candidates, for --modules-info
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

// Lines for the log, kept until the log is open (the platform module has to be loaded before it can be).
std::vector<std::string> pending;
void note(bool warn, const std::string& line) {
    if (elog::path().empty()) pending.push_back((warn ? "WARN: " : "") + line);
    else if (warn) elog::warn(line);
    else elog::info(line);
    if (warn) g_notes.push_back(line);
}

// ---------------------------------------------------------------- checking a module
#define REQUIRE(ptr, what) do { if (!(ptr)) { why = "its " what " is missing (required function not provided)"; return false; } } while (0)

// The table of function pointers a module returned: big enough for what the program uses, and complete.
bool tableSize(const void* api, size_t minSize, const char* kind, std::string& why) {
    uint32_t sz = *(const uint32_t*)api;   // every table begins with its own size
    if (sz < minSize) {
        why = std::string("its ") + kind + " interface table is " + std::to_string(sz) + " bytes; at least " + std::to_string(minSize) + " are required";
        return false;
    }
    return true;
}

bool checkPlatform(const void* api, std::string& why) {
    if (!tableSize(api, EPUBR_PLATFORM_API_MIN_SIZE, "platform", why)) return false;
    auto* a = (const EpubrPlatformApi*)api;
    REQUIRE(a->os_name, "os_name"); REQUIRE(a->pick, "pick"); REQUIRE(a->confirm_move_book, "confirm_move_book"); REQUIRE(a->open_url, "open_url");
    REQUIRE(a->repair_path, "repair_path"); REQUIRE(a->path_key, "path_key"); REQUIRE(a->absolute_path, "absolute_path"); REQUIRE(a->fopen_read, "fopen_read");
    REQUIRE(a->getenv_utf8, "getenv_utf8"); REQUIRE(a->command_line, "command_line"); REQUIRE(a->exe_dir, "exe_dir"); REQUIRE(a->code_page, "code_page");
    REQUIRE(a->config_dir, "config_dir"); REQUIRE(a->home_dir, "home_dir"); REQUIRE(a->system_font_dirs, "system_font_dirs"); REQUIRE(a->local_time, "local_time");
    REQUIRE(a->install_crash_handler, "install_crash_handler");
    return true;
}
bool checkStore(const void* api, std::string& why) {
    if (!tableSize(api, EPUBR_STORE_API_MIN_SIZE, "store", why)) return false;
    auto* a = (const EpubrStoreApi*)api;
    REQUIRE(a->open, "open"); REQUIRE(a->close, "close"); REQUIRE(a->is_open, "is_open"); REQUIRE(a->path, "path"); REQUIRE(a->load_all, "load_all");
    REQUIRE(a->free_loaded, "free_loaded"); REQUIRE(a->tx_begin, "tx_begin"); REQUIRE(a->tx_fail, "tx_fail"); REQUIRE(a->tx_end, "tx_end");
    REQUIRE(a->save_book, "save_book"); REQUIRE(a->remove_book, "remove_book"); REQUIRE(a->save_marks, "save_marks"); REQUIRE(a->save_ignored, "save_ignored");
    REQUIRE(a->save_settings, "save_settings"); REQUIRE(a->clear_library, "clear_library"); REQUIRE(a->prune_orphans, "prune_orphans"); REQUIRE(a->export_to, "export_to");
    REQUIRE(a->is_library_file, "is_library_file"); REQUIRE(a->count_books, "count_books"); REQUIRE(a->find_ids_by_hash, "find_ids_by_hash");
    REQUIRE(a->explain_hash_lookup, "explain_hash_lookup");
    return true;
}
bool checkFormat(const void* api, std::string& why) {
    if (!tableSize(api, EPUBR_FORMAT_API_MIN_SIZE, "format", why)) return false;
    auto* a = (const EpubrFormatApi*)api;
    REQUIRE(a->extensions, "extensions"); REQUIRE(a->open, "open"); REQUIRE(a->close, "close"); REQUIRE(a->info, "info"); REQUIRE(a->read, "read");
    REQUIRE(a->read_font, "read_font"); REQUIRE(a->find_font, "find_font"); REQUIRE(a->load_chapter, "load_chapter"); REQUIRE(a->free_chapter, "free_chapter");
    REQUIRE(a->free_bytes, "free_bytes");
    return true;
}
bool checkLayout(const void* api, std::string& why) {
    if (!tableSize(api, EPUBR_LAYOUT_API_MIN_SIZE, "layout", why)) return false;
    auto* a = (const EpubrLayoutApi*)api;
    REQUIRE(a->layout, "layout"); REQUIRE(a->free_layout, "free_layout");
    return true;
}
bool checkSearch(const void* api, std::string& why) {
    if (!tableSize(api, EPUBR_SEARCH_API_MIN_SIZE, "search", why)) return false;
    auto* a = (const EpubrSearchApi*)api;
    REQUIRE(a->id && *a->id, "id"); REQUIRE(a->label, "label"); REQUIRE(a->kind, "kind"); REQUIRE(a->build_url, "build_url");
    return true;
}

// Checks a descriptor and registers its interface. userFolder: only low-risk kinds are accepted there.
bool registerModule(const EpubrModuleInfo* mi, const std::string& path, const std::string& origin, bool isStatic, bool userFolder, std::string& why) {
    if (!mi) { why = "the entry function returned no descriptor"; return false; }
    // 1. the descriptor: only the fields its advertised size covers may be read
    if (mi->struct_size < EPUBR_MODULE_INFO_MIN_SIZE) {
        why = "its descriptor is " + std::to_string(mi->struct_size) + " bytes; at least " + std::to_string((unsigned)EPUBR_MODULE_INFO_MIN_SIZE) + " are required";
        return false;
    }
    if (!mi->name || !*mi->name || !mi->kind || !mi->api) { why = "its descriptor has no name, kind or interface table"; return false; }
    if (mi->abi_major != EPUBR_ABI_MAJOR) { why = "built for module interface " + std::to_string(mi->abi_major) + ", this program uses " + std::to_string(EPUBR_ABI_MAJOR); return false; }
    std::string kind = mi->kind;
    if (userFolder && kind != EPUBR_KIND_SEARCH && kind != EPUBR_KIND_FORMAT) { why = "a user folder may only hold search and format modules"; return false; }
    for (auto& m : g_list) if (m.name == mi->name) { why = "a module with this name is already loaded"; return false; }
    // 2. the interface table of its kind: big enough, and every required function present
    if (kind == EPUBR_KIND_PLATFORM) { if (g_platform) { why = "a platform module is already loaded"; return false; } if (!checkPlatform(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_STORE) { if (g_store) { why = "a store module is already loaded"; return false; } if (!checkStore(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_LAYOUT) { if (g_layout) { why = "a layout module is already loaded"; return false; } if (!checkLayout(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_FORMAT) { if (!checkFormat(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_SEARCH) { if (!checkSearch(mi->api, why)) return false; }
    else { why = "unknown module kind \"" + kind + "\""; return false; }
    // 3. accepted: register it
    if (kind == EPUBR_KIND_PLATFORM) { g_platform = (const EpubrPlatformApi*)mi->api; g_host.platform = g_platform; }
    else if (kind == EPUBR_KIND_STORE) g_store = (const EpubrStoreApi*)mi->api;
    else if (kind == EPUBR_KIND_LAYOUT) g_layout = (const EpubrLayoutApi*)mi->api;
    else if (kind == EPUBR_KIND_FORMAT) g_formats.push_back((const EpubrFormatApi*)mi->api);
    else g_search.push_back((const EpubrSearchApi*)mi->api);
    modules::Info i;
    i.name = mi->name; i.kind = kind; i.build = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, build) && mi->build ? mi->build : ""; i.path = path; i.version = mi->module_version;
    i.isStatic = isStatic; i.userFolder = userFolder; i.origin = origin; i.info = mi;
    i.shutdownFn = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, shutdown) ? mi->shutdown : nullptr;   // optional trailing field
    g_list.push_back(i);
    return true;
}

}  // namespace

const EpubrPlatformApi* epubr_platform() { return g_platform; }
extern "C" void epubr_module_init(const EpubrHostApi*) {}   // the program itself and built-in modules need no HostApi pointer
extern "C" const EpubrHostApi* epubr_host(void) { return &g_host; }

namespace modules {

#ifdef EPUBR_STATIC_MODULES
namespace {
bool addStatic(const std::string& name, EpubrEntryFn entry, std::string& fatal) {
    std::string why;
    const EpubrModuleInfo* mi = entry(&g_host);
    if (!registerModule(mi, "(built in)", "built in", true, false, why)) { fatal = "The built-in module " + name + " could not be used: " + why; return false; }
    return true;
}
}  // namespace

bool loadPlatform(std::string& fatal) {
    g_folder = "(built in)";
    const char* want = getenv("EPUBR_PLATFORM");   // "null" selects the test platform module
#ifdef _WIN32
    const char* os = "win";
#else
    const char* os = "linux";
#endif
    std::string name = std::string("platform_") + (want && *want ? want : os);
    for (auto& r : staticRegistry())
        if (r.first == name) return addStatic(r.first, r.second, fatal);
    fatal = "The built-in platform module " + name + " is not part of this build.";
    return false;
}

bool loadRest(std::string& fatal) {
    std::vector<std::pair<std::string, EpubrEntryFn>> rest;
    for (auto& r : staticRegistry()) if (r.first.rfind("platform_", 0) != 0) rest.push_back(r);
    std::sort(rest.begin(), rest.end(), [](auto& a, auto& b) { return a.first < b.first; });
    for (auto& r : rest) if (!addStatic(r.first, r.second, fatal)) return false;
    g_ok = true;
    return true;
}
#else
namespace {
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

struct Candidate {
    std::string file;     // epubr_<name>.so
    std::string path;
    std::string origin;
};

// Every module file in the search folders, grouped by file name; within a name, in search order (the best first).
// A file is only considered if it is a regular file named epubr_<something><ext>.
std::map<std::string, std::vector<Candidate>> findCandidates(const std::vector<loc::Dir>& dirs, const std::function<bool(const std::string&)>& wanted) {
    std::map<std::string, std::vector<Candidate>> out;
    std::error_code ec;
    for (auto& d : dirs) {
        fs::path dir = fs::u8path(d.path);
        if (!fs::is_directory(dir, ec)) continue;
        for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
            std::error_code e2;
            if (!it->is_regular_file(e2)) continue;
            std::string n = it->path().filename().u8string();
            size_t el = strlen(LIB_EXT);
            if (n.rfind("epubr_", 0) != 0 || n.size() <= el + 6 || n.compare(n.size() - el, std::string::npos, LIB_EXT) != 0) continue;
            if (!wanted(n)) continue;
            out[n].push_back({n, it->path().u8string(), d.origin});
        }
    }
    return out;
}

// Loads the best usable copy of each module file. A copy outside the program's own folder (a per-user or system install)
// is only used if it was built for exactly this version of the program, so an old installed copy can never be mixed in.
int loadCandidates(const std::map<std::string, std::vector<Candidate>>& cands) {
    int loaded = 0;
    for (auto& kv : cands) {
        bool done = false;
        for (size_t i = 0; i < kv.second.size() && !done; ++i) {
            const Candidate& c = kv.second[i];
            std::string why;
            EpubrEntryFn entry = openLibrary(c.path, why);
            const EpubrModuleInfo* mi = entry ? entry(&g_host) : nullptr;
            if (entry && mi && mi->struct_size >= EPUBR_FIELD_END(EpubrModuleInfo, build) && mi->build && c.origin != "local" && c.origin != "override" && strcmp(mi->build, EPUBR_APP_VERSION) != 0)
                why = std::string("built for epubr ") + mi->build + ", this program is " + EPUBR_APP_VERSION;
            else if (entry && registerModule(mi, c.path, c.origin, false, false, why)) {
                ++loaded;
                done = true;
                for (size_t k = i + 1; k < kv.second.size(); ++k) g_notes.push_back(kv.second[k].path + " (" + kv.second[k].origin + ") is shadowed by " + c.path);
                continue;
            }
            note(true, "Module " + c.path + " (" + c.origin + ") was not used: " + why);
        }
    }
    return loaded;
}
}  // namespace

bool loadPlatform(std::string& fatal) {
#ifdef _WIN32
    SetDllDirectoryW(L"");   // never look for a module's dependencies in the current directory
#endif
    std::vector<loc::Dir> dirs = loc::moduleDirs();
    g_folder = dirs.empty() ? "modules" : dirs[dirs.size() > 1 && dirs[0].origin == "override" ? 1 : 0].path;
    const char* want = getenv("EPUBR_PLATFORM");   // "null" selects the test platform module
#ifdef _WIN32
    const char* os = "win";
#else
    const char* os = "linux";
#endif
    std::string file = std::string("epubr_platform_") + (want && *want ? want : os) + LIB_EXT;
    loadCandidates(findCandidates(dirs, [&](const std::string& n) { return n == file; }));
    if (!g_platform) {
        std::string where;
        for (auto& d : dirs) where += "\n  " + d.path + "  (" + d.origin + ")";
        fatal = "epubr cannot start: the platform module (" + file + ") was not found or could not be loaded in:" + where +
                "\n\nReinstall epubr, or restore the modules folder next to the program.";
        for (auto& p : pending) fatal += "\n" + p;
        return false;
    }
    return true;
}

bool loadRest(std::string& fatal) {
    std::vector<loc::Dir> dirs = loc::moduleDirs();
    std::string order;
    for (auto& d : dirs) order += (order.empty() ? "" : "; ") + d.origin + " " + d.path;
    note(false, "Module search order: " + order);
    loadCandidates(findCandidates(dirs, [](const std::string& n) { return n.rfind("epubr_platform_", 0) != 0; }));

    // The user's own plug-in folder (search and format modules only). Off unless the marker file exists or EPUBR_USER_MODULES=1.
    std::string cfg = plat::configDir();
    const char* um = getenv("EPUBR_USER_MODULES");
    bool allow = (um && std::string(um) == "1") || (!cfg.empty() && fs::exists(fs::u8path(cfg + "/allow_user_modules")));
    if (allow && !cfg.empty()) {
        int u = 0;
        auto cands = findCandidates({{cfg + "/modules", "plugins"}}, [](const std::string&) { return true; });
        for (auto& kv : cands) {
            for (auto& c : kv.second) {
                std::string why;
                EpubrEntryFn entry = openLibrary(c.path, why);
                const EpubrModuleInfo* mi = entry ? entry(&g_host) : nullptr;
                if (entry && registerModule(mi, c.path, "plugins", false, true, why)) { ++u; break; }
                note(true, "Module " + c.path + " (user plug-ins) was not used: " + why);
            }
        }
        if (u) note(false, "User modules folder enabled: " + cfg + "/modules (" + std::to_string(u) + " module(s))");
    }
    std::vector<std::string> missing;
    if (!g_store) missing.push_back("store (epubr_store_*" + std::string(LIB_EXT) + ")");
    if (g_formats.empty()) missing.push_back("book format (epubr_format_*" + std::string(LIB_EXT) + ")");
    if (!g_layout) missing.push_back("layout (epubr_layout_*" + std::string(LIB_EXT) + ")");
    if (!missing.empty()) {
        fatal = "epubr cannot start: required modules are missing or could not be loaded. Searched:";
        for (auto& d : dirs) fatal += "\n  " + d.path + "  (" + d.origin + ")";
        fatal += "\n";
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
    // Newest first; each module once. The list is emptied first so a second call (or a call from a shutdown function) does nothing.
    std::vector<Info> done;
    done.swap(g_list);
    for (auto it = done.rbegin(); it != done.rend(); ++it) if (it->shutdownFn) it->shutdownFn();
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
        s += "  " + m.kind + "  " + m.name + "  v" + std::to_string(m.version) + "  build " + m.build + (m.isStatic ? "  (built in)" : "  " + m.path + "  [" + m.origin + "]") + (m.userFolder ? "  [user folder]" : "") + "\n";
    for (auto& n : g_notes) s += "  note: " + n + "\n";
    return s;
}

}  // namespace modules
