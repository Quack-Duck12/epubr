// Platform module for Linux and other Unix systems.
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <string>

#include "../common/strout.h"
#include "epubr/mod_platform.h"

namespace fs = std::filesystem;
using strout::err;
using strout::put;

namespace {

std::string run(const char* cmd) {
    FILE* p = popen(cmd, "r");
    if (!p) return "";
    char b[4096];
    std::string s;
    while (fgets(b, sizeof b, p)) s += b;
    int rc = pclose(p);
    while (!s.empty() && (s.back() == 10 || s.back() == 13)) s.pop_back();
    return rc == 0 ? s : "";
}
bool haveZenity() { return system("command -v zenity >/dev/null 2>&1") == 0; }
bool haveKdialog() { return system("command -v kdialog >/dev/null 2>&1") == 0; }

int pick(int what, char* out, size_t cap, char* e, size_t ecap) {
    const char* zen = nullptr;
    const char* kde = nullptr;
    const char* noTool = "";
    switch (what) {
        case EPUBR_PICK_EPUB:
            zen = "zenity --file-selection --title='Open book' --file-filter='EPUB | *.epub' 2>/dev/null";
            kde = "kdialog --getopenfilename . '*.epub' 2>/dev/null";
            noTool = "Install zenity or kdialog, or drag a file onto the window";
            break;
        case EPUBR_PICK_FOLDER:
            zen = "zenity --file-selection --directory --title='Add a folder of books' 2>/dev/null";
            kde = "kdialog --getexistingdirectory . 2>/dev/null";
            noTool = "Install zenity or kdialog, or drag a folder onto the window";
            break;
        case EPUBR_PICK_BACKUP_OPEN:
            zen = "zenity --file-selection --title='Restore epubr backup' --file-filter='epubr library | *.db *.ini' 2>/dev/null";
            kde = "kdialog --getopenfilename . '*.db *.ini' 2>/dev/null";
            noTool = "Install zenity or kdialog to select a backup file";
            break;
        case EPUBR_PICK_BACKUP_SAVE:
            zen = "zenity --file-selection --save --confirm-overwrite --title='Export epubr backup' --filename='epubr-library-backup.db' 2>/dev/null";
            kde = "kdialog --getsavefilename epubr-library-backup.db '*.db' 2>/dev/null";
            noTool = "Install zenity or kdialog to save a backup file";
            break;
        default: return 0;
    }
    std::string r;
    if (haveZenity()) r = run(zen);
    else if (haveKdialog()) r = run(kde);
    else { err(noTool, e, ecap); return 0; }
    if (r.empty()) return 0;
    put(r, out, cap);
    return 1;
}

int confirmMoveBook() {
    if (haveZenity())
        return system("zenity --question --title='Move EPUB' --text='Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.' 2>/dev/null") == 0;
    if (haveKdialog())
        return system("kdialog --yesno 'Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.' --title 'Move EPUB' 2>/dev/null") == 0;
    return 0;
}

int openUrl(const char* url, char* e, size_t ecap) {
    if (system("command -v xdg-open >/dev/null 2>&1") != 0) { err("Install xdg-open to open links", e, ecap); return 0; }
    pid_t p = fork();
    if (p < 0) { err("Could not open the link", e, ecap); return 0; }
    if (p == 0) {  // double fork so no zombie is left; exec directly, never through a shell
        if (fork() == 0) {
            int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
            setsid();
            execlp("xdg-open", "xdg-open", url, (char*)nullptr);
            _exit(127);
        }
        _exit(0);
    }
    waitpid(p, nullptr, 0);
    return 1;
}

size_t repairPath(const char* in, char* out, size_t cap) { return put(in, out, cap); }   // names are raw bytes here
size_t pathKey(const char* in, char* out, size_t cap) { return put(in, out, cap); }

size_t absolutePath(const char* in, char* out, size_t cap) {
    std::error_code ec;
    fs::path p(in);
    fs::path a = fs::weakly_canonical(p, ec);
    if (ec) { ec.clear(); a = fs::absolute(p, ec); if (ec) return put(in, out, cap); a = a.lexically_normal(); }
    return put(a.string(), out, cap);
}

void* fopenRead(const char* path, char* e, size_t ecap) {
    FILE* f = fopen(path, "rb");
    if (!f) err(std::strerror(errno), e, ecap);
    return f;
}

size_t getenvUtf8(const char* name, char* out, size_t cap) {
    const char* v = getenv(name);
    return put(v ? v : "", out, cap);
}

int commandLine(int argc, char** argv, void (*each)(void*, const char*), void* ud) {
    for (int i = 0; i < argc; ++i) each(ud, argv[i] ? argv[i] : "");
    return 0;
}

size_t exeDir(char* out, size_t cap) {
    std::error_code ec;
    fs::path p = fs::read_symlink("/proc/self/exe", ec);
    return put(ec ? std::string() : p.parent_path().string(), out, cap);
}

unsigned codePage() { return 0; }

std::string env(const char* n) { const char* v = getenv(n); return v ? v : ""; }

size_t homeDir(char* out, size_t cap) { return put(env("HOME"), out, cap); }

size_t configDir(char* out, size_t cap) {
    std::string x = env("XDG_CONFIG_HOME"), h = env("HOME"), d;
    if (!x.empty()) d = x + "/epubr";
    else if (!h.empty()) d = h + "/.config/epubr";
    return put(d, out, cap);
}

void systemFontDirs(void (*each)(void*, const char*), void* ud) {
    std::string h = env("HOME"), x = env("XDG_DATA_HOME");
    each(ud, "/usr/share/fonts");
    each(ud, "/usr/local/share/fonts");
    each(ud, "/System/Library/Fonts");
    each(ud, "/Library/Fonts");
    if (!h.empty()) {
        each(ud, (h + "/.fonts").c_str());
        each(ud, (h + "/Library/Fonts").c_str());
        each(ud, (x.empty() ? h + "/.local/share/fonts" : x + "/fonts").c_str());
    }
}

void localTime(int64_t t, int* f) {
    time_t tt = (time_t)t;
    std::tm r{};
    localtime_r(&tt, &r);
    f[0] = r.tm_sec; f[1] = r.tm_min; f[2] = r.tm_hour; f[3] = r.tm_mday; f[4] = r.tm_mon;
    f[5] = r.tm_year; f[6] = r.tm_wday; f[7] = r.tm_yday; f[8] = r.tm_isdst;
}

void (*g_report)(const char*) = nullptr;
void crashSignal(int sig) {
    const char* n = sig == SIGSEGV ? "SIGSEGV (invalid memory access)" : sig == SIGABRT ? "SIGABRT (abort)" : sig == SIGFPE ? "SIGFPE (arithmetic error)" :
                    sig == SIGILL ? "SIGILL (illegal instruction)" : "signal";
    if (g_report) g_report((std::string("signal ") + std::to_string(sig) + " " + n).c_str());
    signal(sig, SIG_DFL);
    raise(sig);
}
void installCrashHandler(void (*report)(const char*)) {
    g_report = report;
    for (int sig : {SIGSEGV, SIGABRT, SIGFPE, SIGILL}) signal(sig, crashSignal);
#ifdef SIGBUS
    signal(SIGBUS, crashSignal);
#endif
}

const EpubrPlatformApi API = {
    sizeof(EpubrPlatformApi), "Linux/Unix", EPUBR_PLAT_TILDE_HOME | EPUBR_PLAT_SCAN_ROOT_BOOKS,
    pick, confirmMoveBook, openUrl,
    repairPath, pathKey, absolutePath, fopenRead, getenvUtf8, commandLine, exeDir, codePage,
    configDir, homeDir, systemFontDirs, localTime, installCrashHandler,
};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "platform_linux", EPUBR_KIND_PLATFORM, EPUBR_VERSION, &API, nullptr};

}  // namespace

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(platform_linux)(const EpubrHostApi*) { return &INFO; }
