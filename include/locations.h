// Where epubr looks for its modules and bundled resources (themes, fonts). The order is always the same, on every
// platform, and the first folder that has a file wins:
//   1. override  an explicit folder for development: EPUBR_MODULE_DIR (modules) or EPUBR_RESOURCE_DIR (resources)
//   2. local     next to the running program (the build folder while developing, or the install folder itself)
//   3. user      the per-user install: %LOCALAPPDATA%\epubr, $XDG_DATA_HOME/epubr or ~/.local/share/epubr
//   4. system    the system-wide install: %ProgramFiles%\epubr, /usr/local/share/epubr, /usr/share/epubr
// So a development build never silently picks up an older installed copy, and a program started without its files
// beside it still finds an installed copy. This is the only place that knows these folders.
#pragma once
#include <string>
#include <vector>

namespace loc {
struct Dir {
    std::string path;   // UTF-8
    std::string origin; // "override", "local", "user" or "system"
};

std::string exeDir();                        // the folder of the running program, "" if it cannot be found
std::string userDataDir();                   // the per-user install folder (not necessarily existing)
std::vector<std::string> systemDirs();       // the system-wide install folders (not necessarily existing)
std::vector<Dir> moduleDirs();               // folders that may hold epubr_<name> modules, in search order
std::vector<Dir> resourceDirs(const std::string& name);   // the bundled "themes" or "fonts" folders that exist, in search order
}  // namespace loc
