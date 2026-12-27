// What differs between the systems the tests run on. Include after the standard headers.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>

// A folder for scratch files, as UTF-8 with forward slashes. run.sh sets EPUBR_TEST_TMP.
inline std::string testTmp() {
    const char* e = getenv("EPUBR_TEST_TMP");
    if (e && *e) return e;
#ifdef _WIN32
    std::string t = std::filesystem::temp_directory_path().generic_u8string();
    while (!t.empty() && t.back() == '/') t.pop_back();
    return t;
#else
    return "/tmp";
#endif
}
#ifdef _WIN32
inline int setenv(const char* k, const char* v, int) { return _putenv_s(k, v); }
inline int unsetenv(const char* k) { return _putenv_s(k, ""); }
#define popen _popen
#define pclose _pclose
#endif
