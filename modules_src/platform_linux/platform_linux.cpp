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
#include <vector>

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

// Runs a dialog tool without a shell, so no text is ever interpreted. -1: it could not be run.
int runTool(const std::vector<std::string>& args, std::string& out) {
    int fd[2];
    if (pipe(fd) != 0) return -1;
    pid_t p = fork();
    if (p < 0) { close(fd[0]); close(fd[1]); return -1; }
    if (p == 0) {
        dup2(fd[1], 1);
        close(fd[0]); close(fd[1]);
        std::vector<char*> v;
        for (auto& a : args) v.push_back(const_cast<char*>(a.c_str()));
        v.push_back(nullptr);
        execvp(v[0], v.data());
        _exit(127);
    }
    close(fd[1]);
    char b[512];
    ssize_t n;
    while ((n = read(fd[0], b, sizeof b)) > 0) out.append(b, (size_t)n);
    close(fd[0]);
    int st = 0;
    if (waitpid(p, &st, 0) != p || !WIFEXITED(st) || WEXITSTATUS(st) == 127) return -1;
    while (!out.empty() && out.back() == '\n') out.pop_back();
    return WEXITSTATUS(st);
}

std::string markup(const std::string& s) {   // zenity reads --text as Pango markup
    std::string o;
    for (char c : s) o += c == '&' ? "&amp;" : c == '<' ? "&lt;" : c == '>' ? "&gt;" : std::string(1, c);
    return o;
}

int moduleWarning(const EpubrModuleWarning* items, uint32_t n, uint8_t* remove, int* remember) {
    if (env("DISPLAY").empty() && env("WAYLAND_DISPLAY").empty()) return EPUBR_WARN_UNAVAILABLE;
    bool zen = haveZenity();
    if (!zen && !haveKdialog()) return EPUBR_WARN_UNAVAILABLE;
    std::string text = "epubr found files that are not part of this installation or have changed.\n"
                       "A module is a program and can do anything you can. Load only modules you trust.\n";
    for (uint32_t i = 0; i < n; ++i) text += std::string("\n") + items[i].name + ": " + items[i].reason + "\n" + items[i].path + "\nSHA-256 " + items[i].sha256 + "\n";
    const char* keys[] = {"once", "always", "remove", "exit"};
    const char* labels[] = {"Load them this time", "Load them and do not ask again", "Remove modules...", "Exit epubr"};
    std::vector<std::string> a;
    if (zen) {
        a = {"zenity", "--list", "--radiolist", "--title=epubr: module warning", "--width=760", "--height=480", "--text=" + markup(text),
             "--column=", "--column=key", "--column=Action", "--hide-column=2", "--print-column=2"};
        for (int i = 0; i < 4; ++i) { a.push_back(i == 3 ? "TRUE" : "FALSE"); a.push_back(keys[i]); a.push_back(labels[i]); }
    } else {
        a = {"kdialog", "--title", "epubr: module warning", "--menu", text};
        for (int i = 0; i < 4; ++i) { a.push_back(keys[i]); a.push_back(labels[i]); }
    }
    std::string out;
    int rc = runTool(a, out);
    if (rc == 1) return EPUBR_WARN_EXIT;              // closed or cancelled
    if (rc != 0) return EPUBR_WARN_UNAVAILABLE;
    if (out == "once" || out == "always") { *remember = out == "always"; return EPUBR_WARN_CONTINUE; }
    if (out != "remove") return EPUBR_WARN_EXIT;
    if (zen) a = {"zenity", "--list", "--checklist", "--title=Remove modules", "--width=520", "--height=360", "--column=", "--column=Module", "--separator=\n", "--print-column=2"};
    else a = {"kdialog", "--title", "Remove modules", "--separate-output", "--checklist", "Modules to delete:"};
    for (uint32_t i = 0; i < n; ++i) {
        if (zen) { a.push_back("FALSE"); a.push_back(items[i].name); }
        else { a.push_back(items[i].name); a.push_back(items[i].name); a.push_back("off"); }
    }
    out.clear();
    runTool(a, out);                                  // cancelled: nothing chosen, the warning is shown again
    std::string chosen = "\n" + out + "\n";
    for (uint32_t i = 0; i < n; ++i) remove[i] = chosen.find(std::string("\n") + items[i].name + "\n") != std::string::npos;
    return EPUBR_WARN_REMOVE;
}

int confirm(const char* title, const char* text) {
    std::string out;
    if (haveZenity()) return runTool({"zenity", "--question", "--no-markup", "--default-cancel", std::string("--title=") + title, std::string("--text=") + text}, out) == 0;
    if (haveKdialog()) return runTool({"kdialog", "--title", title, "--warningyesno", text}, out) == 0;
    return 0;
}

const EpubrPlatformApi API = {
    sizeof(EpubrPlatformApi), "Linux/Unix", EPUBR_PLAT_TILDE_HOME | EPUBR_PLAT_SCAN_ROOT_BOOKS,
    pick, confirmMoveBook, openUrl,
    repairPath, pathKey, absolutePath, fopenRead, getenvUtf8, commandLine, exeDir, codePage,
    configDir, homeDir, systemFontDirs, localTime, installCrashHandler, moduleWarning, confirm,
};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "platform_linux", EPUBR_KIND_PLATFORM, EPUBR_VERSION, &API, nullptr, nullptr, nullptr, nullptr, 0};

}  // namespace

EPUBR_MODULE_ENTRY(platform_linux)(const EpubrHostApi*) { return &INFO; }
