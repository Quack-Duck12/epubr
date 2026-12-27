// Finds, loads and checks the modules. This file, locations.cpp and the platform modules are the only places with
// operating-system specific code: loading a library needs the OS before the platform module exists.
//
// Lifecycle contract
//   * A module in a file is only opened if the installation record of its folder (modules.manifest) matches it, or the
//     user approved it in the warning dialog or acknowledged exactly this file before. The platform module is the one
//     exception: it provides that dialog, so it is loaded and the log says so.
//   * An accepted module is started after the modules it depends on: init() (if any), then it is registered. Only
//     registered modules are ever called afterwards. Without dependencies the order is: platform, then by name.
//   * shutdown() calls shutdown_checked (or shutdown) of every registered module in the reverse order, once.
//   * If start-up stops half way the program still calls shutdown().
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
#include "modpolicy.h"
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
bool g_exit = false;
std::vector<std::string> g_unused;   // "name: why it was not used", for --modules-info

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

// ---------------------------------------------------------------- one candidate module
struct Cand {
    std::string name, file, path, origin, sha;
    bool isStatic = false, plugin = false;
    EpubrEntryFn entry = nullptr;
    modpolicy::Trust trust = modpolicy::Trust::Shipped;
    const EpubrModuleInfo* mi = nullptr;
    std::vector<modpolicy::Dep> deps;
};

void unusable(const Cand& c, const std::string& why) {
    note(true, "Module " + c.path + " (" + c.origin + ") was not used: " + why);
    g_unused.push_back(c.name + ": " + why);
}

// Checks the descriptor and the table of its kind; nothing is registered and nothing else is called.
bool validate(Cand& c, std::string& why) {
    const EpubrModuleInfo* mi = c.mi;
    if (!mi) { why = "the entry function returned no descriptor"; return false; }
    // only the fields the advertised size covers may be read
    if (mi->struct_size < EPUBR_MODULE_INFO_MIN_SIZE) {
        why = "its descriptor is " + std::to_string(mi->struct_size) + " bytes; at least " + std::to_string((unsigned)EPUBR_MODULE_INFO_MIN_SIZE) + " are required";
        return false;
    }
    if (!mi->name || !*mi->name || !mi->kind || !mi->api) { why = "its descriptor has no name, kind or interface table"; return false; }
    if (mi->abi_major != EPUBR_ABI_MAJOR) { why = "built for module interface " + std::to_string(mi->abi_major) + ", this program uses " + std::to_string(EPUBR_ABI_MAJOR); return false; }
    std::string kind = mi->kind;
    if (c.plugin && kind != EPUBR_KIND_SEARCH && kind != EPUBR_KIND_FORMAT) { why = "a user folder may only hold search and format modules"; return false; }
    if (kind == EPUBR_KIND_PLATFORM) { if (!checkPlatform(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_STORE) { if (!checkStore(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_LAYOUT) { if (!checkLayout(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_FORMAT) { if (!checkFormat(mi->api, why)) return false; }
    else if (kind == EPUBR_KIND_SEARCH) { if (!checkSearch(mi->api, why)) return false; }
    else { why = "unknown module kind \"" + kind + "\""; return false; }
    c.deps.clear();
    if (EPUBR_HAS_FIELD(mi, EpubrModuleInfo, n_deps) && mi->n_deps) {
        if (!mi->deps || mi->n_deps > 64) { why = "its dependency list is invalid"; return false; }
        for (uint32_t i = 0; i < mi->n_deps; ++i) {
            const EpubrModuleDep& d = mi->deps[i];
            if (!d.name || !*d.name) { why = "a dependency has no name"; return false; }
            c.deps.push_back({d.name, (d.flags & EPUBR_DEP_OPTIONAL) != 0, d.min_version, d.max_version});
        }
    }
    const char* build = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, build) && mi->build ? mi->build : "";
    if (!c.isStatic && c.origin != "local" && c.origin != "override" && strcmp(build, EPUBR_APP_VERSION) != 0) {
        why = std::string("built for epubr ") + build + ", this program is " + EPUBR_APP_VERSION;
        return false;
    }
    return true;
}

// Initialises a validated module and makes its interface available.
bool start(const Cand& c, std::string& why) {
    const EpubrModuleInfo* mi = c.mi;
    std::string kind = mi->kind;
    for (auto& m : g_list) if (m.name == mi->name) { why = "a module with this name is already loaded"; return false; }
    if ((kind == EPUBR_KIND_PLATFORM && g_platform) || (kind == EPUBR_KIND_STORE && g_store) || (kind == EPUBR_KIND_LAYOUT && g_layout)) {
        why = "a " + kind + " module is already loaded";
        return false;
    }
    if (EPUBR_HAS_FIELD(mi, EpubrModuleInfo, init) && mi->init) {
        int rc = mi->init();
        if (rc != 0) { why = "its init function failed (returned " + std::to_string(rc) + ")"; return false; }
    }
    if (kind == EPUBR_KIND_PLATFORM) { g_platform = (const EpubrPlatformApi*)mi->api; g_host.platform = g_platform; }
    else if (kind == EPUBR_KIND_STORE) g_store = (const EpubrStoreApi*)mi->api;
    else if (kind == EPUBR_KIND_LAYOUT) g_layout = (const EpubrLayoutApi*)mi->api;
    else if (kind == EPUBR_KIND_FORMAT) g_formats.push_back((const EpubrFormatApi*)mi->api);
    else g_search.push_back((const EpubrSearchApi*)mi->api);
    modules::Info i;
    i.name = mi->name; i.kind = kind; i.build = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, build) && mi->build ? mi->build : ""; i.path = c.path;
    i.version = mi->module_version; i.isStatic = c.isStatic; i.userFolder = c.plugin; i.origin = c.origin; i.info = mi;
    i.trust = c.isStatic ? "" : modpolicy::label(c.trust);
    i.shutdownFn = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, shutdown) ? mi->shutdown : nullptr;
    i.shutdownChecked = EPUBR_HAS_FIELD(mi, EpubrModuleInfo, shutdown_checked) ? mi->shutdown_checked : nullptr;
    g_list.push_back(i);
    return true;
}

// Starts the validated modules in dependency order. A module whose required dependency did not start is not started.
void startAll(std::vector<Cand>& cands) {
    std::vector<modpolicy::Node> nodes;
    for (auto& m : g_list) nodes.push_back({m.name, m.version, {}});   // already running (the platform)
    std::map<std::string, const Cand*> by;
    for (auto& c : cands) {
        if (!by.emplace(c.mi->name, &c).second) { unusable(c, "a module with this name is already loaded"); continue; }
        nodes.push_back({c.mi->name, c.mi->module_version, c.deps});
    }
    modpolicy::Order o = modpolicy::resolve(nodes);
    for (auto& kv : o.rejected) if (by.count(kv.first)) unusable(*by[kv.first], kv.second);
    for (auto& name : o.order) {
        if (!by.count(name)) continue;
        const Cand& c = *by[name];
        std::string why;
        for (auto& d : c.deps) {
            bool up = std::any_of(g_list.begin(), g_list.end(), [&](const modules::Info& m) { return m.name == d.name; });
            if (!d.optional && !up) { why = "it requires module \"" + d.name + "\", which did not start"; break; }
        }
        if (!why.empty() || !start(c, why)) unusable(c, why);
    }
}

bool missingRequired(std::string& fatal, const std::string& searched) {
    std::vector<std::string> missing;
    if (!g_store) missing.push_back("store (epubr_store_*)");
    if (g_formats.empty()) missing.push_back("book format (epubr_format_*)");
    if (!g_layout) missing.push_back("layout (epubr_layout_*)");
    if (missing.empty()) return false;
    fatal = "epubr cannot start: files it needs are missing or could not be loaded." + searched;
    for (auto& m : missing) fatal += "\n  - " + m;
    for (auto& u : g_unused) fatal += "\n  " + u;
    fatal += "\n\nRepair or reinstall epubr. The log (epubr.log) says why a module was refused.";
    return true;
}

}  // namespace

const EpubrPlatformApi* epubr_platform() { return g_platform; }
extern "C" void epubr_module_init(const EpubrHostApi*) {}   // the program itself and built-in modules need no HostApi pointer
extern "C" const EpubrHostApi* epubr_host(void) { return &g_host; }

namespace modules {

#ifdef EPUBR_STATIC_MODULES
namespace {
Cand builtIn(const std::string& name, EpubrEntryFn entry) {
    Cand c;
    c.name = name; c.isStatic = true; c.origin = "built in"; c.path = "(built in)";
    c.mi = entry(&g_host);
    return c;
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
        if (r.first == name) {
            Cand c = builtIn(r.first, r.second);
            std::string why;
            if (validate(c, why) && start(c, why)) return true;
            fatal = "The built-in module " + name + " could not be used: " + why;
            return false;
        }
    fatal = "The built-in platform module " + name + " is not part of this build.";
    return false;
}

bool loadRest(std::string& fatal, bool) {
    std::vector<std::pair<std::string, EpubrEntryFn>> rest;
    for (auto& r : staticRegistry()) if (r.first.rfind("platform_", 0) != 0) rest.push_back(r);
    std::sort(rest.begin(), rest.end(), [](auto& a, auto& b) { return a.first < b.first; });
    std::vector<Cand> cands;
    for (auto& r : rest) {
        Cand c = builtIn(r.first, r.second);
        std::string why;
        if (!validate(c, why)) { fatal = "The built-in module " + r.first + " could not be used: " + why; return false; }
        cands.push_back(c);
    }
    startAll(cands);
    if (missingRequired(fatal, "")) return false;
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

// Every module file in the folders, grouped by file name; within a name in search order (the best first).
using Groups = std::map<std::string, std::vector<Cand>>;
void findCandidates(Groups& out, const std::vector<loc::Dir>& dirs, const std::function<bool(const std::string&)>& wanted, bool plugin) {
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
            Cand c;
            c.file = n; c.name = n.substr(6, n.size() - 6 - el); c.path = it->path().u8string(); c.origin = d.origin; c.plugin = plugin;
            out[n].push_back(c);
        }
    }
}

// What is known about a file without opening it as a library.
void classify(Cand& c, std::map<std::string, modpolicy::Manifest>& manifests) {
    c.sha = modpolicy::fileSha256(c.path);
    if (c.plugin) { c.trust = modpolicy::Trust::External; return; }
    std::string dir = fs::u8path(c.path).parent_path().u8string();
    if (!manifests.count(dir)) manifests[dir] = modpolicy::loadManifest(dir);
    c.trust = modpolicy::classify(manifests[dir], c.file, c.sha, EPUBR_APP_VERSION);
}

// Opens the library and checks what it describes. Each file is opened once.
bool openAndValidate(Cand& c, std::string& why) {
    static std::map<std::string, std::pair<const EpubrModuleInfo*, std::string>> opened;
    auto it = opened.find(c.path);
    if (it == opened.end()) {
        std::string err;
        EpubrEntryFn entry = openLibrary(c.path, err);
        const EpubrModuleInfo* mi = entry ? entry(&g_host) : nullptr;
        it = opened.emplace(c.path, std::make_pair(mi, err)).first;
    }
    c.mi = it->second.first;
    if (!c.mi && !it->second.second.empty()) { why = it->second.second; return false; }
    return validate(c, why);
}

std::string ackFile() {
    std::string cfg = plat::configDir();
    return cfg.empty() ? std::string() : cfg + "/module_acks.txt";
}

struct Selection {
    std::vector<Cand> ready;     // validated, may be started
    std::vector<Cand> ask;       // not opened: the user has to decide
};

// For every file name the best copy that is usable, or that needs the user's decision.
Selection select(const Groups& groups, const std::set<std::string>& approved, std::set<std::string>& refused) {
    Selection s;
    std::map<std::string, modpolicy::Manifest> manifests;
    modpolicy::Acks acks = ackFile().empty() ? modpolicy::Acks() : modpolicy::loadAcks(ackFile());
    if (acks.damaged) note(true, "The list of acknowledged modules is damaged and is ignored");
    for (auto& g : groups) {
        for (size_t i = 0; i < g.second.size(); ++i) {
            Cand c = g.second[i];
            if (refused.count(c.path)) continue;
            classify(c, manifests);
            bool installed = c.origin == "user" || c.origin == "system";
            std::string why;
            if (c.trust == modpolicy::Trust::OtherVersion && installed) why = "installed by another version of epubr";
            else if (c.trust != modpolicy::Trust::Shipped && !approved.count(c.path) && !acks.has(c.name, c.sha)) { s.ask.push_back(c); }
            else if (openAndValidate(c, why)) s.ready.push_back(c);
            if (!why.empty()) { refused.insert(c.path); unusable(c, why); continue; }
            for (size_t k = i + 1; k < g.second.size(); ++k) g_notes.push_back(g.second[k].path + " (" + g.second[k].origin + ") is shadowed by " + c.path);
            break;
        }
    }
    return s;
}

// Deletes the chosen files after a confirmation.
void removeModules(const std::vector<Cand>& chosen, std::set<std::string>& refused) {
    if (chosen.empty()) return;
    std::string text = "Delete these module files permanently?\n";
    for (auto& c : chosen) text += "\n" + c.path;
    if (!EPUBR_HAS_FIELD(g_platform, EpubrPlatformApi, confirm) || !g_platform->confirm || !g_platform->confirm("Remove modules", text.c_str())) {
        note(false, "Module removal was not confirmed: nothing was deleted");
        return;
    }
    modpolicy::Acks acks = ackFile().empty() ? modpolicy::Acks() : modpolicy::loadAcks(ackFile());
    for (auto& c : chosen) {
        std::error_code ec;
        if (fs::remove(fs::u8path(c.path), ec) && !ec) {
            note(false, "Removed module " + c.path);
            acks.forget(c.name);
        } else {
            refused.insert(c.path);
            unusable(c, "it could not be removed (" + ec.message() + ") and is not loaded");
        }
    }
    std::string err;
    if (!ackFile().empty() && !modpolicy::saveAcks(ackFile(), acks, err)) note(true, "Could not update the acknowledged modules: " + err);
}

// Asks about flagged modules until none is left. Returns the modules to start; false if the user chose Exit.
template <class Discover>
bool settle(Discover discover, bool interactive, std::vector<Cand>& ready) {
    std::set<std::string> approved, refused;
    for (;;) {
        Groups groups = discover();
        Selection s = select(groups, approved, refused);
        if (s.ask.empty()) { ready = s.ready; return true; }
        int action = EPUBR_WARN_UNAVAILABLE, remember = 0;
        std::vector<uint8_t> remove(s.ask.size(), 0);
        if (interactive && EPUBR_HAS_FIELD(g_platform, EpubrPlatformApi, module_warning) && g_platform->module_warning) {
            std::vector<EpubrModuleWarning> items;
            for (auto& c : s.ask) items.push_back({c.name.c_str(), modpolicy::reason(c.trust), c.path.c_str(), c.sha.c_str()});
            action = g_platform->module_warning(items.data(), (uint32_t)items.size(), remove.data(), &remember);
        }
        if (action == EPUBR_WARN_EXIT) { note(false, "Exit was chosen at the module warning"); g_exit = true; return false; }
        if (action == EPUBR_WARN_REMOVE) {
            std::vector<Cand> chosen;
            for (size_t i = 0; i < s.ask.size(); ++i) if (remove[i]) chosen.push_back(s.ask[i]);
            removeModules(chosen, refused);
        } else if (action == EPUBR_WARN_CONTINUE) {
            std::string file = ackFile(), err;
            modpolicy::Acks acks = remember && !file.empty() ? modpolicy::loadAcks(file) : modpolicy::Acks();
            for (auto& c : s.ask) {
                approved.insert(c.path);
                note(false, "Module " + c.path + " (" + modpolicy::label(c.trust) + ") was approved by the user, SHA-256 " + c.sha);
                acks.add(c.name, c.sha);
            }
            if (remember && !file.empty()) {
                acks.damaged = false;
                if (!modpolicy::saveAcks(file, acks, err)) note(true, "Could not remember the choice: " + err);
            }
        } else {
            for (auto& c : s.ask) {
                refused.insert(c.path);
                unusable(c, std::string("it needs your approval (") + modpolicy::label(c.trust) + ")" +
                                (interactive ? " and no dialog could be shown" : "; start epubr normally to review it"));
            }
        }
    }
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
    Groups groups;
    findCandidates(groups, dirs, [&](const std::string& n) { return n == file; }, false);
    std::map<std::string, modpolicy::Manifest> manifests;
    for (auto& g : groups)
        for (auto c : g.second) {
            if (g_platform) { g_notes.push_back(c.path + " (" + c.origin + ") is shadowed"); continue; }
            classify(c, manifests);
            std::string why;
            if (c.trust == modpolicy::Trust::OtherVersion && (c.origin == "user" || c.origin == "system")) why = "installed by another version of epubr";
            else if (openAndValidate(c, why) && start(c, why)) {
                // it provides the warning dialog, so it cannot be held back by it
                if (c.trust != modpolicy::Trust::Shipped) note(true, "The platform module " + c.path + " is " + modpolicy::label(c.trust) + " and was loaded without asking");
                continue;
            }
            unusable(c, why);
        }
    if (!g_platform) {
        std::string where;
        for (auto& d : dirs) where += "\n  " + d.path + "  (" + d.origin + ")";
        fatal = "epubr cannot start: the platform module (" + file + ") was not found or could not be loaded in:" + where +
                "\n\nRepair or reinstall epubr.";
        for (auto& p : pending) fatal += "\n" + p;
        return false;
    }
    return true;
}

bool loadRest(std::string& fatal, bool interactive) {
    std::vector<loc::Dir> dirs = loc::moduleDirs();
    std::string order, searched;
    for (auto& d : dirs) { order += (order.empty() ? "" : "; ") + d.origin + " " + d.path; searched += "\n  " + d.path + "  (" + d.origin + ")"; }
    note(false, "Module search order: " + order);
    // The user's own plug-in folder (search and format modules only). Off unless the marker file exists or EPUBR_USER_MODULES=1.
    std::string cfg = plat::configDir();
    const char* um = getenv("EPUBR_USER_MODULES");
    bool allow = (um && std::string(um) == "1") || (!cfg.empty() && fs::exists(fs::u8path(cfg + "/allow_user_modules")));
    auto discover = [&]() {
        Groups g;
        findCandidates(g, dirs, [](const std::string& n) { return n.rfind("epubr_platform_", 0) != 0; }, false);
        if (allow && !cfg.empty()) findCandidates(g, {{cfg + "/modules", "plugins"}}, [](const std::string&) { return true; }, true);
        return g;
    };
    std::vector<Cand> ready;
    if (!settle(discover, interactive, ready)) { fatal.clear(); return false; }
    // plug-ins start after the installed modules
    std::stable_partition(ready.begin(), ready.end(), [](const Cand& c) { return !c.plugin; });
    startAll(ready);
    if (missingRequired(fatal, "\nSearched:" + searched)) return false;
    g_ok = true;
    return true;
}
#endif

void showFatal(const std::string& text) {
    fprintf(stderr, "%s\n", text.c_str());
    if (getenv("EPUBR_NO_DIALOG")) return;   // automated runs: never wait for someone to close a box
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
    for (auto it = done.rbegin(); it != done.rend(); ++it) {
        if (it->shutdownChecked) {
            int rc = it->shutdownChecked();
            if (rc != 0) note(true, "Module " + it->name + " reported a problem while shutting down (code " + std::to_string(rc) + ")");
        } else if (it->shutdownFn) it->shutdownFn();
    }
}

bool ready() { return g_ok; }
bool exitRequested() { return g_exit; }
bool writeManifest(const std::string& dir, const std::vector<std::string>& files, std::string& err) {
    return modpolicy::writeManifest(dir, files, EPUBR_APP_VERSION, err);
}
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
        s += "  " + m.kind + "  " + m.name + "  v" + std::to_string(m.version) + "  build " + m.build + (m.isStatic ? "  (built in)" : "  " + m.path + "  [" + m.origin + "]") + (m.trust.empty() ? std::string() : "  " + m.trust) + (m.userFolder ? "  [user folder]" : "") + "\n";
    for (auto& u : g_unused) s += "  not used: " + u + "\n";
    for (auto& n : g_notes) s += "  note: " + n + "\n";
    return s;
}

}  // namespace modules
