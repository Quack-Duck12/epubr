// Platform module for Windows: wide-character APIs underneath, UTF-8 at the interface.
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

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

bool validUtf8(const std::string& s) {
    const unsigned char* p = (const unsigned char*)s.data();
    size_t n = s.size(), i = 0;
    while (i < n) {
        unsigned char c = p[i];
        int len = c < 0x80 ? 1 : (c >= 0xC2 && c <= 0xDF) ? 2 : (c >= 0xE0 && c <= 0xEF) ? 3 : (c >= 0xF0 && c <= 0xF4) ? 4 : 0;
        if (!len || i + len > n) return false;
        for (int k = 1; k < len; ++k) if ((p[i + k] & 0xC0) != 0x80) return false;
        if (len == 3 && c == 0xE0 && p[i + 1] < 0xA0) return false;
        if (len == 3 && c == 0xED && p[i + 1] >= 0xA0) return false;
        if (len == 4 && c == 0xF0 && p[i + 1] < 0x90) return false;
        if (len == 4 && c == 0xF4 && p[i + 1] >= 0x90) return false;
        i += len;
    }
    return true;
}

std::wstring widen(const std::string& s, UINT cp) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(cp, 0, s.data(), (int)s.size(), &w[0], n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, nullptr, nullptr);
    return s;
}
std::string repair(const std::string& s) {
    if (validUtf8(s)) return s;
    std::wstring w = widen(s, CP_ACP);
    return w.empty() ? s : narrow(w);
}
std::wstring nativePath(const std::string& utf8) { return widen(validUtf8(utf8) ? utf8 : repair(utf8), CP_UTF8); }

std::string pickFile(bool save, const wchar_t* filter, const wchar_t* title, const wchar_t* ext) {
    wchar_t buf[MAX_PATH * 4] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = filter;
    o.lpstrFile = buf;
    o.nMaxFile = (DWORD)(sizeof buf / sizeof buf[0]);
    o.lpstrTitle = title;
    o.lpstrDefExt = ext;
    o.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | (save ? (OFN_OVERWRITEPROMPT) : (OFN_FILEMUSTEXIST));
    if (save ? !GetSaveFileNameW(&o) : !GetOpenFileNameW(&o)) return "";
    return narrow(buf);
}
std::string pickDir() {
    CoInitialize(nullptr);
    wchar_t buf[MAX_PATH * 4] = L"";
    BROWSEINFOW b{};
    b.lpszTitle = L"Add a folder of books";
    b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&b);
    if (!pidl) return "";
    bool ok = SHGetPathFromIDListW(pidl, buf);
    CoTaskMemFree(pidl);
    return ok ? narrow(buf) : std::string();
}

int pick(int what, char* out, size_t cap, char*, size_t) {
    std::string r;
    switch (what) {
        case EPUBR_PICK_EPUB: r = pickFile(false, L"EPUB books (*.epub)\0*.epub\0All files\0*.*\0", L"Open book", L"epub"); break;
        case EPUBR_PICK_FOLDER: r = pickDir(); break;
        case EPUBR_PICK_BACKUP_OPEN: r = pickFile(false, L"epubr library (*.db)\0*.db\0Old epubr backup (*.ini)\0*.ini\0All files\0*.*\0", L"Restore epubr backup", L"db"); break;
        case EPUBR_PICK_BACKUP_SAVE: r = pickFile(true, L"epubr library (*.db)\0*.db\0All files\0*.*\0", L"Export epubr backup", L"db"); break;
        default: return 0;
    }
    if (r.empty()) return 0;
    put(r, out, cap);
    return 1;
}

int confirmMoveBook() {
    return MessageBoxW(nullptr, L"Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.", L"Move EPUB",
                       MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND) == IDYES;
}

int openUrl(const char* url, char* e, size_t ecap) {
    std::wstring w = widen(url, CP_UTF8);
    if (w.empty()) { err("Bad link", e, ecap); return 0; }
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) { err("Could not open the link", e, ecap); return 0; }
    return 1;
}

size_t repairPath(const char* in, char* out, size_t cap) { return put(repair(in), out, cap); }

size_t pathKey(const char* in, char* out, size_t cap) {
    std::wstring w = nativePath(in);
    for (auto& c : w) if (c == L'/') c = L'\\';
    if (!w.empty()) CharLowerBuffW(&w[0], (DWORD)w.size());
    return put(narrow(w), out, cap);
}

size_t absolutePath(const char* in, char* out, size_t cap) {
    std::error_code ec;
    fs::path a = fs::absolute(fs::path(nativePath(in)), ec);
    if (ec) return put(in, out, cap);
    return put(narrow(a.lexically_normal().wstring()), out, cap);
}

void* fopenRead(const char* path, char* e, size_t ecap) {
    std::wstring w = nativePath(path);
    FILE* f = _wfopen(w.c_str(), L"rb");
    if (!f) err("error " + std::to_string(errno) + " (" + std::strerror(errno) + ")", e, ecap);
    return f;
}

size_t getenvUtf8(const char* name, char* out, size_t cap) {
    std::wstring wn = widen(name, CP_UTF8);
    const wchar_t* v = _wgetenv(wn.c_str());
    return put(v ? narrow(v) : std::string(), out, cap);
}

int commandLine(int argc, char** argv, void (*each)(void*, const char*), void* ud) {
    int n = 0;
    LPWSTR* w = CommandLineToArgvW(GetCommandLineW(), &n);
    if (w && n > 0) {
        for (int i = 0; i < n; ++i) each(ud, narrow(std::wstring(w[i])).c_str());
        LocalFree(w);
        return 1;
    }
    if (w) LocalFree(w);
    for (int i = 0; i < argc; ++i) each(ud, argv[i] ? argv[i] : "");
    return 0;
}

size_t exeDir(char* out, size_t cap) {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof buf / sizeof buf[0]));
    if (n == 0 || n >= sizeof buf / sizeof buf[0]) return put("", out, cap);
    std::wstring w(buf, n);
    size_t sl = w.find_last_of(L"\\/");
    return put(narrow(sl == std::wstring::npos ? w : w.substr(0, sl)), out, cap);
}

unsigned codePage() { return GetACP(); }

std::string env(const char* n) { char b[4096]; getenvUtf8(n, b, sizeof b); return b; }

size_t homeDir(char* out, size_t cap) { return put(env("USERPROFILE"), out, cap); }

size_t configDir(char* out, size_t cap) {
    std::string a = env("APPDATA");
    return put(a.empty() ? std::string() : a + "/epubr", out, cap);
}

void systemFontDirs(void (*each)(void*, const char*), void* ud) {
    std::string w = env("WINDIR");
    each(ud, ((w.empty() ? std::string("C:/Windows") : w) + "/Fonts").c_str());
    std::string l = env("LOCALAPPDATA");
    if (!l.empty()) each(ud, (l + "/Microsoft/Windows/Fonts").c_str());
}

void localTime(int64_t t, int* f) {
    time_t tt = (time_t)t;
    std::tm r{};
    localtime_s(&r, &tt);
    f[0] = r.tm_sec; f[1] = r.tm_min; f[2] = r.tm_hour; f[3] = r.tm_mday; f[4] = r.tm_mon;
    f[5] = r.tm_year; f[6] = r.tm_wday; f[7] = r.tm_yday; f[8] = r.tm_isdst;
}

void (*g_report)(const char*) = nullptr;
LONG WINAPI crashFilter(EXCEPTION_POINTERS* ep) {
    char b[64];
    std::string m = "Windows exception ";
    if (ep && ep->ExceptionRecord) {
        snprintf(b, sizeof b, "0x%08lX", (unsigned long)ep->ExceptionRecord->ExceptionCode);
        m += b;
        if (ep->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
            ULONG_PTR kind = ep->ExceptionRecord->ExceptionInformation[0];
            snprintf(b, sizeof b, "0x%llX", (unsigned long long)ep->ExceptionRecord->ExceptionInformation[1]);
            m += std::string(" (access violation: ") + (kind == 0 ? "reading" : kind == 1 ? "writing" : "executing") + " address " + b + ")";
        }
        void* addr = ep->ExceptionRecord->ExceptionAddress;
        HMODULE mod = nullptr;
        char name[MAX_PATH] = "";
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)addr, &mod) && mod) {
            GetModuleFileNameA(mod, name, MAX_PATH);
            snprintf(b, sizeof b, "+0x%llX", (unsigned long long)((char*)addr - (char*)mod));
            std::string n = name;
            size_t sl = n.find_last_of("\\/");
            m += " at " + (sl == std::string::npos ? n : n.substr(sl + 1)) + b;
        }
    }
    if (g_report) g_report(m.c_str());
    return EXCEPTION_CONTINUE_SEARCH;   // Windows then ends the program as usual
}
void installCrashHandler(void (*report)(const char*)) {
    g_report = report;
    SetUnhandledExceptionFilter(crashFilter);
}

int ask(const std::string& text, const wchar_t* title, UINT flags) {
    return MessageBoxW(nullptr, widen(text, CP_UTF8).c_str(), title, flags | MB_SETFOREGROUND | MB_TASKMODAL);
}

int moduleWarning(const EpubrModuleWarning* items, uint32_t n, uint8_t* remove, int* remember) {
    std::string text = "epubr found files that are not part of this installation or have changed.\n"
                       "A module is a program and can do anything you can. Load only modules you trust.\n";
    for (uint32_t i = 0; i < n; ++i) {
        if (i == 6) { text += "\n... and " + std::to_string(n - i) + " more (see epubr.log)\n"; break; }
        text += std::string("\n") + items[i].name + ": " + items[i].reason + "\n" + items[i].path + "\n";
    }
    text += "\nYes: load them\nNo: choose modules to remove\nCancel: exit epubr";
    int r = ask(text, L"epubr: module warning", MB_YESNOCANCEL | MB_ICONWARNING | MB_DEFBUTTON3);
    if (r == IDYES) {
        *remember = ask("Do not ask again for these exact files?", L"epubr", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
        return EPUBR_WARN_CONTINUE;
    }
    if (r == IDNO) {
        for (uint32_t i = 0; i < n; ++i)
            remove[i] = ask(std::string("Remove the module ") + items[i].name + "?\n\n" + items[i].path, L"Remove modules", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES;
        return EPUBR_WARN_REMOVE;
    }
    return r == IDCANCEL ? EPUBR_WARN_EXIT : EPUBR_WARN_UNAVAILABLE;
}

int confirm(const char* title, const char* text) {
    return ask(text, widen(title, CP_UTF8).c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

const EpubrPlatformApi API = {
    sizeof(EpubrPlatformApi), "Windows", 0,
    pick, confirmMoveBook, openUrl,
    repairPath, pathKey, absolutePath, fopenRead, getenvUtf8, commandLine, exeDir, codePage,
    configDir, homeDir, systemFontDirs, localTime, installCrashHandler, moduleWarning, confirm,
};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1, "platform_win", EPUBR_KIND_PLATFORM, EPUBR_VERSION, &API, nullptr, nullptr, nullptr, nullptr, 0};

}  // namespace

EPUBR_MODULE_ENTRY(platform_win)(const EpubrHostApi*) { return &INFO; }
