// Platform module for tests: nothing touches the desktop. Dialogs are cancelled, links are only counted, the clock and
// the folders are fixed, so flows can run without a display or a user.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "../common/strout.h"
#include "epubr/mod_platform.h"

using strout::err;
using strout::put;

namespace {
std::string g_lastUrl;
int pick(int, char*, size_t, char* e, size_t ecap) { err("no dialogs in the null platform", e, ecap); return 0; }
int confirm() { return 0; }
int openUrl(const char* url, char*, size_t) { g_lastUrl = url; return 1; }
size_t same(const char* in, char* out, size_t cap) { return put(in, out, cap); }
void* fopenRead(const char* path, char* e, size_t ecap) { FILE* f = fopen(path, "rb"); if (!f) err("cannot open", e, ecap); return f; }
size_t getenvUtf8(const char* n, char* out, size_t cap) { const char* v = getenv(n); return put(v ? v : "", out, cap); }
int commandLine(int argc, char** argv, void (*each)(void*, const char*), void* ud) { for (int i = 0; i < argc; ++i) each(ud, argv[i]); return 0; }
size_t exeDir(char* out, size_t cap) { return put(".", out, cap); }
unsigned codePage() { return 0; }
size_t config(char* out, size_t cap) { const char* v = getenv("EPUBR_TEST_CONFIG"); return put(v ? v : "/tmp/epubr-test", out, cap); }
size_t home(char* out, size_t cap) { return put("/tmp/epubr-home", out, cap); }
void fonts(void (*)(void*, const char*), void*) {}
void localTime(int64_t, int* f) { int v[9] = {0, 0, 12, 1, 0, 100, 6, 0, 0}; for (int i = 0; i < 9; ++i) f[i] = v[i]; }
void crash(void (*)(const char*)) {}
// Tests answer the module warning through the environment: EPUBR_TEST_WARNING = continue | remember | exit |
// remove:<name>[,<name>] (only the first time, then continue); unset = no dialog. EPUBR_TEST_CONFIRM=1 confirms.
int moduleWarning(const EpubrModuleWarning* items, uint32_t n, uint8_t* remove, int* remember) {
    static bool removed = false;
    const char* v = getenv("EPUBR_TEST_WARNING");
    std::string a = v ? v : "";
    if (a == "exit") return EPUBR_WARN_EXIT;
    if (a == "continue" || a == "remember") { *remember = a == "remember"; return EPUBR_WARN_CONTINUE; }
    if (a.rfind("remove:", 0) != 0) return EPUBR_WARN_UNAVAILABLE;
    if (removed) return EPUBR_WARN_CONTINUE;
    removed = true;
    std::string names = "," + a.substr(7) + ",";
    for (uint32_t i = 0; i < n; ++i) remove[i] = names.find(std::string(",") + items[i].name + ",") != std::string::npos;
    return EPUBR_WARN_REMOVE;
}
int yes(const char*, const char*) { const char* v = getenv("EPUBR_TEST_CONFIRM"); return v && std::string(v) == "1"; }
const EpubrPlatformApi API = {sizeof(EpubrPlatformApi), "Test", 0, pick, confirm, openUrl, same, same, same, fopenRead, getenvUtf8, commandLine,
                              exeDir, codePage, config, home, fonts, localTime, crash, moduleWarning, yes};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "platform_null", EPUBR_KIND_PLATFORM, EPUBR_VERSION, &API, nullptr, nullptr, nullptr, nullptr, 0};
}  // namespace

EPUBR_MODULE_ENTRY(platform_null)(const EpubrHostApi*) { return &INFO; }
