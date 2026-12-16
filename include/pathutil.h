// UTF-8 safe file path helpers. All paths inside epubr are UTF-8 std::string; these convert at the OS boundary
// (wide-character APIs on Windows) so names like "Alpha’s Pen Pal" or "Brontë" work everywhere.
#pragma once
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace pu {
bool validUtf8(const std::string& s);
std::filesystem::path toPath(const std::string& utf8);   // never throws; on Windows repairs ANSI-encoded names
std::string toUtf8(const std::filesystem::path& p);
// Windows only: a path that is not valid UTF-8 was probably stored in the ANSI code page. Returns the UTF-8 form.
// Elsewhere (names are raw bytes) the input is returned unchanged.
std::string repair(const std::string& s);
bool exists(const std::string& utf8, std::string* why = nullptr);
bool isDir(const std::string& utf8);
long long fileSize(const std::string& utf8);
bool fileStat(const std::string& utf8, long long& size, long long& mtimeSeconds);   // false if it is not a readable file
std::string absolute(const std::string& utf8);          // absolute, normalised, UTF-8
std::string key(const std::string& utf8);               // for comparing two paths (Windows: case and slash insensitive)
bool hasEpubExt(const std::string& utf8);
// every .epub below dir; errors are described in err (and skipped entries are counted in skipped)
std::vector<std::string> scanEpubs(const std::string& dir, bool recursive, std::string* err, int* skipped = nullptr);
FILE* fopenRead(const std::string& utf8, std::string* why = nullptr);
std::string getenvUtf8(const char* name);
// The program's arguments as UTF-8. On Windows main() gets them in the ANSI code page, which turns every character it
// cannot hold into '?' (a Chinese file name opened by double-click or "Open with" on an English system); this reads the
// wide command line instead. converted is set when that path was taken.
std::vector<std::string> commandLineArgs(int argc, char** argv, bool* converted = nullptr);
std::string exeDir();                                    // folder of the running program, UTF-8, no trailing slash
std::string escapeBytes(const std::string& s);           // non-ASCII bytes as \xNN, for log lines
unsigned acpCodePage();                                  // Windows ANSI code page, 0 elsewhere
}
