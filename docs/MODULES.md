# epubr modules

epubr is a small program that loads **modules** at start: shared libraries (`epubr_<name>.dll` on Windows,
`epubr_<name>.so` on Linux) in a `modules` folder next to the program. Each module covers one job behind a small C
interface, so a job can be changed, tested or ported without touching the rest.

```
epubr(.exe)                              the program: window, drawing, fonts, screens, input
modules/
  epubr_platform_win.dll / _linux.so     operating system: dialogs, open a link, folders, DPI, crash hook
  epubr_store_sqlite                     the library database (SQLite)
  epubr_format_epub                      opens EPUB books, turns chapters into blocks (lexbor, miniz)
  epubr_layout_basic                     blocks to positioned lines
  epubr_search_ecosia                    "Search online": builds the address (a word becomes "define <word>")
  epubr_search_wiktionary                "Search online" with the Wiktionary dictionary
```

`epubr --modules-info` lists what was loaded (kind, name, version, build, path). The same text goes to the log.

## What the program needs

Required: one **platform**, one **store**, one **layout** and at least one **format** module. Without one of them the
program shows a message naming the missing kind and the folder it looked in, and exits. **Search** modules are optional:
with none, Search online says so. A module that cannot be used (damaged file, built for another interface version, a
second module of a single-instance kind) is skipped and the reason is logged; the program starts without it.

Modules are looked for only in `modules/` next to the program (found from the program's own path, never the current
folder or PATH). On Windows the DLL search is restricted to the application and system folders.

**Your own modules.** Search and format modules may also live in `<settings folder>/modules` (`%APPDATA%\epubr\modules`,
`~/.config/epubr/modules`). That folder is ignored until you create an empty file `allow_user_modules` next to it (or set
`EPUBR_USER_MODULES=1`), because a module is native code with full access to your files. Platform, store and layout modules
are never accepted from there.

Environment variables for development: `EPUBR_MODULE_DIR` (use another folder), `EPUBR_PLATFORM=null` (use the test
platform module, `make modules/epubr_platform_null.so`).

## The interface (include/epubr/)

| Header | Content |
|---|---|
| `abi.h` | Entry point, `EpubrModuleInfo`, `EpubrHostApi` (what the program gives a module), version, export macros |
| `mod_platform.h` | dialogs, open URL, path and file primitives, folders, time, crash handler |
| `mod_store.h` | the library database: books, bookmarks, ignored files, settings, transactions |
| `mod_format.h` | open a book; metadata, contents, chapters as blocks of runs; fonts; the flat chapter model |
| `mod_layout.h` | chapter to words and lines; text is measured through callbacks into the program |
| `mod_search.h` | build the web address for a search term |

Every module exports one function, `epubr_module_entry(const EpubrHostApi*)`, and returns a descriptor with its name,
kind, interface version (`abi_major` must match the program's; `abi_minor` only ever adds fields at the end of structs) and
a table of function pointers. Rules for everything that crosses the boundary:

* plain C types only: fixed-width integers, floats, UTF-8 NUL-terminated strings, pointers to such structs, handles;
* memory is released by whoever allocated it (a module that returns a buffer also exports the function that frees it);
* no exceptions cross the boundary: failures are return codes plus an error text;
* every struct begins with its own size; functions are main-thread only unless the header says otherwise (a format module
  may be used from several threads at once as long as each thread has its own book);
* modules never link raylib and never touch the window: they ask the program (`EpubrHostApi`, the measure callbacks).

The program keeps its own C++ interfaces (`db.h`, `epub.h`, `layout.h`, `dialog.h`, `pathutil.h`). `host/modules/*_adapter.cpp`
implement them over the module tables, so the screens never see the C structs.

## Building

    make                      the program and every module (modules/ next to the program)
    make STATIC_MODULES=1     one single executable with the modules built in (tests, debugging)
    make modules/epubr_platform_null.so    the test platform module

Linux modules link `libstdc++` and `libgcc` statically (they do not depend on the system's C++ library version) and are
built position independent (`lib/Linux/liblexbor_pic.a`, `libsqlite3_pic.a`). Windows modules and the program link their runtime
statically (`-static`), so a Windows install needs no extra runtime DLLs beyond what Windows itself provides. Only
`epubr_module_entry` is exported from a module (`-fvisibility=hidden`).

Each module has its sources and the helpers it shares with the program listed at the top of the `makefile`
(`mod_<name>_SRC`, `_SHARE`, `_CSRC`, `_LIBS`). `include/epubr/version.h` holds the version compiled into the program and
every module; the release scripts write it from their version option.

## Writing a module

The smallest module is a search provider (`modules_src/search_ecosia/search_ecosia.cpp`):

```cpp
#include "../common/strout.h"
#include "../common/urlenc.h"
#include "epubr/mod_search.h"
#include "epubr/module_support.h"

namespace {
size_t buildUrl(const char* term, char* out, size_t cap) {
    return strout::put("https://example.org/search?q=" + urlenc::query(term ? term : ""), out, cap);
}
const EpubrSearchApi API = {sizeof(EpubrSearchApi), "example", "Example site", "web", buildUrl};
const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), EPUBR_ABI_MAJOR, EPUBR_ABI_MINOR, 1,
                              "search_example", EPUBR_KIND_SEARCH, EPUBR_VERSION, &API, nullptr};
}

extern "C" EPUBR_EXPORT const EpubrModuleInfo* EPUBR_ENTRY(search_example)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
```

To add it to the build: add `search_example` to `MODS` and its `mod_search_example_SRC` / `_SHARE` lines in the `makefile`
(copy the Ecosia lines), add its entry to the table at the top of `host/modules/loader.cpp` (used by `STATIC_MODULES=1`), add a
`<Component>` for it in `installer/Package.wxs` and its name to `RequiredModules` in `installer/build.ps1` and
`REQUIRED_MODULES` in `installer/build-linux.sh`. A module that is not required (a search site) can instead simply be copied
into the user's modules folder (see above).

A new book format (`format_*`) implements `EpubrFormatApi`: `open`, `info` (title, authors, spine, contents), `read`,
`load_chapter` (returns the chapter as flat blocks of runs, see `mod_format.h`) and the free functions. The program picks the
module whose `extensions` match the file name.

## Source map

    host/main.cpp               start-up and the main loop
    host/app/                   application state (app.h) and the screens: home, reader, panels, library, input
    host/ui/                    widgets, text fields, the right-click menu and "search online"
    host/core/                  log, paths, hashing, fonts, covers, page counts, text editing
    host/gfx/                   font atlas, shapes, display scale (the raylib users)
    host/modules/               the loader and the adapters over the module tables
    include/                    headers of the program; include/epubr/ the module interface
    modules_src/<name>/         the modules; modules_src/common/ holds what several of them share
    third_party/                raylib headers, lexbor, SQLite, miniz, stb, tinycthread, picosha2

## Tests

`tests/v14/run.sh` builds every module into one test program (module sources with `-DEPUBR_STATIC_MODULE`) and runs the unit
tests, including `test_modules.cpp` (descriptors, the null platform, search addresses, the store, the format and layout
modules through their C interfaces), then `test_loader.sh`, which runs the real program against copies of the real `modules/`
folder with modules missing, damaged, built for another interface version and placed in the user folder.
`tests/fonts/run.sh` exercises embedded fonts through the format and layout modules.

## Porting to another operating system

Write `modules_src/platform_<os>/platform_<os>.cpp` implementing `EpubrPlatformApi` (copy `platform_linux.cpp` and replace
what differs: dialogs, opening a link, the settings and font folders, the crash handler), add it to the makefile's
`PLATFORM_MODULE` choice and to the loader's name table. Nothing else in the program contains operating-system code,
except the loader itself (loading a library needs the OS before the platform module exists).
