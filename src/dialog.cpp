#include "dialog.h"
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shellapi.h>

static std::string pickWindowsFile(bool save, const wchar_t* filter, const wchar_t* title, const wchar_t* ext, std::string& err) {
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
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out((size_t)n, 0);
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, &out[0], n, nullptr, nullptr);
    out.pop_back();
    (void)err;
    return out;
}
std::string pickEpub(std::string& err) { return pickWindowsFile(false, L"EPUB books (*.epub)\0*.epub\0All files\0*.*\0", L"Open book", L"epub", err); }
std::string pickFolder(std::string& err) {
    (void)err;
    CoInitialize(nullptr);
    wchar_t buf[MAX_PATH * 4] = L"";
    BROWSEINFOW b{};
    b.lpszTitle = L"Add a folder of books";
    b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&b);
    if (!pidl) return "";
    bool ok = SHGetPathFromIDListW(pidl, buf);
    CoTaskMemFree(pidl);
    if (!ok) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out((size_t)n, 0);
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, &out[0], n, nullptr, nullptr);
    out.pop_back();
    return out;
}
std::string pickBackupFile(std::string& err) { return pickWindowsFile(false, L"epubr library (*.db)\0*.db\0Old epubr backup (*.ini)\0*.ini\0All files\0*.*\0", L"Restore epubr backup", L"db", err); }
std::string saveBackupFile(std::string& err) { return pickWindowsFile(true, L"epubr library (*.db)\0*.db\0All files\0*.*\0", L"Export epubr backup", L"db", err); }
bool confirmMoveBook() { return MessageBoxW(nullptr, L"Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.", L"Move EPUB", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES; }
bool openUrl(const std::string& url, std::string& err) {
    int n = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    if (n <= 1) { err = "Bad link"; return false; }
    std::wstring w((size_t)n, 0);
    MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, &w[0], n);
    if ((INT_PTR)ShellExecuteW(nullptr, L"open", w.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) { err = "Could not open the link"; return false; }
    return true;
}
#else
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
static std::string run(const char* cmd) {
    FILE* p = popen(cmd, "r");
    if (!p) return "";
    char b[4096];
    std::string s;
    while (fgets(b, sizeof b, p)) s += b;
    int rc = pclose(p);
    while (!s.empty() && (s.back() == 10 || s.back() == 13)) s.pop_back();
    return rc == 0 ? s : "";
}

std::string pickEpub(std::string& err) {
    if (system("command -v zenity >/dev/null 2>&1") == 0)
        return run("zenity --file-selection --title='Open book' --file-filter='EPUB | *.epub' 2>/dev/null");
    if (system("command -v kdialog >/dev/null 2>&1") == 0)
        return run("kdialog --getopenfilename . '*.epub' 2>/dev/null");
    err = "Install zenity or kdialog, or drag a file onto the window";
    return "";
}
std::string pickFolder(std::string& err) {
    if (system("command -v zenity >/dev/null 2>&1") == 0)
        return run("zenity --file-selection --directory --title='Add a folder of books' 2>/dev/null");
    if (system("command -v kdialog >/dev/null 2>&1") == 0)
        return run("kdialog --getexistingdirectory . 2>/dev/null");
    err = "Install zenity or kdialog, or drag a folder onto the window";
    return "";
}
std::string pickBackupFile(std::string& err) {
    if (system("command -v zenity >/dev/null 2>&1") == 0)
        return run("zenity --file-selection --title='Restore epubr backup' --file-filter='epubr library | *.db *.ini' 2>/dev/null");
    if (system("command -v kdialog >/dev/null 2>&1") == 0)
        return run("kdialog --getopenfilename . '*.db *.ini' 2>/dev/null");
    err = "Install zenity or kdialog to select a backup file"; return "";
}
std::string saveBackupFile(std::string& err) {
    if (system("command -v zenity >/dev/null 2>&1") == 0)
        return run("zenity --file-selection --save --confirm-overwrite --title='Export epubr backup' --filename='epubr-library-backup.db' 2>/dev/null");
    if (system("command -v kdialog >/dev/null 2>&1") == 0)
        return run("kdialog --getsavefilename epubr-library-backup.db '*.db' 2>/dev/null");
    err = "Install zenity or kdialog to save a backup file"; return "";
}
bool openUrl(const std::string& url, std::string& err) {
    if (system("command -v xdg-open >/dev/null 2>&1") != 0) { err = "Install xdg-open to open links"; return false; }
    pid_t p = fork();
    if (p < 0) { err = "Could not open the link"; return false; }
    if (p == 0) {  // double fork so no zombie is left; exec directly, never through a shell
        if (fork() == 0) {
            int nul = open("/dev/null", O_RDWR);
            if (nul >= 0) { dup2(nul, 0); dup2(nul, 1); dup2(nul, 2); }
            setsid();
            execlp("xdg-open", "xdg-open", url.c_str(), (char*)nullptr);
            _exit(127);
        }
        _exit(0);
    }
    waitpid(p, nullptr, 0);
    return true;
}
bool confirmMoveBook() {
    if (system("command -v zenity >/dev/null 2>&1") == 0)
        return system("zenity --question --title='Move EPUB' --text='Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.' 2>/dev/null") == 0;
    if (system("command -v kdialog >/dev/null 2>&1") == 0)
        return system("kdialog --yesno 'Move this EPUB into your Books folder? The original file will be removed after the copy succeeds.' --title 'Move EPUB' 2>/dev/null") == 0;
    return false;
}
#endif
