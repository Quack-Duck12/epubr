#include "dialog.h"
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>

std::string pickEpub(std::string& err) {
    wchar_t buf[MAX_PATH * 4] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.lpstrFilter = L"EPUB books (*.epub)\0*.epub\0All files\0*.*\0";
    o.lpstrFile = buf;
    o.nMaxFile = (DWORD)(sizeof buf / sizeof buf[0]);
    o.lpstrTitle = L"Open book";
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (!GetOpenFileNameW(&o)) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, buf, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out((size_t)n - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, &out[0], n, nullptr, nullptr);
    (void)err;
    return out;
}
#else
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
#endif
