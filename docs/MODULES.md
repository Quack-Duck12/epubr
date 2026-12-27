# epubr modules (reference)

epubr is a small program that loads **modules** at start: shared libraries (`epubr_<name>.dll` on Windows,
`epubr_<name>.so` on Linux) in a `modules` folder next to the program. Each module covers one job behind a small C
interface, so a job can be changed, tested or ported without touching the rest. The long, step-by-step guide (how it
works, how to build, how to write a module) is on the wiki page **Modules**; this file is the reference kept with the code.

```
epubr(.exe)                              the program: window, drawing, fonts, screens, input
epubr_platform_win.dll / _linux.so       core libraries, next to the program (module.mk: MOD_CORE := yes)
epubr_store_sqlite                       the library database (SQLite)
epubr_format_epub                        opens EPUB books (lexbor, miniz)
epubr_layout_basic                       blocks to positioned lines
modules/epubr_search_*                   optional modules, including your own
```

`epubr --modules-info` lists what was loaded (kind, name, version, build, path and where it was found). The same text goes
to the log.

## Where the program looks (modules and bundled resources)

The order is the same on every platform and the first folder that has a file wins:

| # | Origin | Modules | Themes, fonts |
|---|---|---|---|
| 1 | `override` | `EPUBR_MODULE_DIR` | `EPUBR_RESOURCE_DIR/<themes or fonts>` |
| 2 | `local` | the program folder, then `modules/` in it | `themes/`, `fonts/`, `assets/...` next to the program, or in the source tree |
| 3 | `user` | `%LOCALAPPDATA%\epubr\modules`, `$XDG_DATA_HOME/epubr/modules` or `~/.local/share/epubr/modules` | the same folder with `themes`, `fonts` |
| 4 | `system` | `%ProgramFiles%\epubr\modules`, `/usr/local/share/epubr/modules`, `/usr/share/epubr/modules` | the same folders |

So a development build never silently picks up an older installed copy, while a program started without its files beside it
still finds an installed one. Details:

* A module is identified by its file name (`epubr_store_sqlite.so`). If several folders hold one, the first wins and the later
  copies are reported as "shadowed" in the log and as `note:` lines in `--modules-info`.
* A module found in the `user` or `system` folder must have been built for exactly the same program version or it is
  refused and logged.
* Themes and fonts that **you** put in your settings folder (`%APPDATA%\epubr\themes`, `~/.config/epubr/themes`, likewise
  `fonts`) always win over the bundled ones, as before; the four tiers above only decide which *bundled* copy is used.
* A folder is only used if it is a real folder; only regular files named `epubr_<name>.<dll|so>` are considered, and every
  one is checked (below) before it is used.

**Your own modules.** Search and format modules may also live in `<settings folder>/modules` (`%APPDATA%\epubr\modules`,
`~/.config/epubr/modules`). That folder is ignored until you create an empty file `allow_user_modules` next to it (or set
`EPUBR_USER_MODULES=1`), because a module is native code with full access to your files. Platform, store and layout modules
are never accepted from there.

Other environment variables for development: `EPUBR_PLATFORM=null` (use the test platform module, `make
modules/epubr_platform_null.so`).

## Which modules are loaded without asking

The program folder and each modules folder have an `epubr.manifest`, written by `make` and the release scripts, with the SHA-256 of every shipped
file. Before a module is opened it is compared with that record:

| State | Meaning |
|---|---|
| shipped | listed, same checksum, same version: loaded |
| modified | listed, but the file has changed |
| other version | written by another epubr version (in `user` / `system` folders such a copy is simply skipped) |
| external | not listed, no record, or from your own modules folder |

For the last three, a warning offers to load them this time, load them and remember, remove them (after a confirmation)
or exit. Nothing of such a file is run before you choose. A remembered choice is stored in `module_acks.txt` in the
settings folder and applies to that name and checksum only. `--modules-info` and `--help` never ask and never load them.
If you build a module yourself and copy it into `modules/`, you will be asked once.

The record detects changed and foreign files. It is **not** a signature: whoever can write to the modules folder can also
rewrite it. The platform module shows the warning, so it is loaded even when it does not match (the log says so).

## Dependencies, start and shutdown (module interface 1.1)

A descriptor may end with `init`, `shutdown_checked`, `deps` and `n_deps` (older 1.0 descriptors still load). Modules start
after the modules they depend on (name and `module_version` range; optional dependencies may be absent). A module with a
missing dependency, a cycle or a failing `init` is not used, nor is anything that requires it. Shutdown runs in reverse
order; a non-zero `shutdown_checked` result is logged. The bundled modules declare no dependencies.

## What the program needs

Required: one **platform**, one **store**, one **layout** and at least one **format** module. If one is missing the program
shows a message listing the folders it searched and exits (after shutting down what it had already loaded). **Search**
modules are optional: with none, Search online says so. A module that cannot be used (damaged file, wrong interface
version, malformed tables, a second module of a single-instance kind) is skipped and the reason is logged; the program starts
without it.

## The interface (include/epubr/)

| Header | Content |
|---|---|
| `abi.h` | Entry point, `EpubrModuleInfo`, `EpubrHostApi` (what the program gives a module), version, `EPUBR_MODULE_ENTRY`, size helpers |
| `mod_platform.h` | dialogs, open URL, path and file primitives, folders, time, crash handler |
| `mod_store.h` | the library database: books, bookmarks, ignored files, settings, transactions |
| `mod_format.h` | open a book; metadata, contents, chapters as blocks of runs; fonts; the flat chapter model |
| `mod_layout.h` | chapter to words and lines; text is measured through callbacks into the program |
| `mod_search.h` | build the web address for a search term |

Every module defines one entry function with `EPUBR_MODULE_ENTRY(<name>)(const EpubrHostApi* host)` and returns a descriptor
with its name, kind, interface version and a table of function pointers. Rules for everything that crosses the boundary:

* plain C types only: fixed-width integers, floats, UTF-8 NUL-terminated strings, pointers to such structs, handles;
* memory is released by whoever allocated it (a module that returns a buffer also exports the function that frees it);
* no exceptions cross the boundary: failures are return codes plus an error text;
* every struct begins with its own size; functions are main-thread only unless the header says otherwise (a format module
  may be used from several threads at once as long as each thread has its own book);
* modules never link raylib and never touch the window: they ask the program (`EpubrHostApi`, the measure callbacks).

### What the loader checks before it uses a module

1. the file is a regular file named `epubr_<name>.<ext>` and exports `epubr_module_entry`;
2. the descriptor is at least `EPUBR_MODULE_INFO_MIN_SIZE` bytes (`struct_size` first) and `abi_major` equals the program's;
3. name, kind and table pointer are present; the name is unused; for single-instance kinds the kind is unused;
4. the function table is at least the 1.0 size of its kind (`EPUBR_<KIND>_API_MIN_SIZE`) and every required function pointer
   is set; strings the table promises (id, label, extensions, os name) are set;
5. outside the local folder the build string equals the program's.

A newer minor version only **appends** fields. The program reads an optional field only if the table advertises it
(`EPUBR_HAS_FIELD(table, Type, field)`); an older module simply lacks it. Nothing is called on a module that failed a check.

### Lifecycle

`entry` is called once, with the `EpubrHostApi`. If the descriptor passes the checks the module is *registered*: the
platform first, then the rest in file-name order (static builds: name order), then user modules. At exit (and when start-up
stops half-way, and for `--modules-info`/`--help`) the program calls `shutdown` of every registered module **once, in reverse
order of registration**. A refused module is never shut down, and neither is one whose descriptor is too small to hold the
`shutdown` field. A `shutdown` function must not call back into the program.

## Building

    make                      the program and every module (modules/ next to the program)
    make STATIC_MODULES=1     one single executable with the modules built in (tests, debugging)
    make test                 build the single-executable configuration and run the tests (Linux)
    make print-modules        the modules a normal build makes (what the release scripts package)
    make epubr_platform_null.so    the test platform module (.dll on Windows)

**Adding a module = adding a folder.** Every folder directly under `modules_src/` that contains `.cpp` or `.c` files (at any
depth) is a module (`modules_src/common` holds helpers and is not one). It is found, compiled and linked into
`modules/epubr_<folder>.dll|.so`; nothing in the `makefile`, the loader, the release scripts or the MSI lists it. Every
module also gets `modules_src/common/{module_support,log_shim,log_op}.cpp`. Optionally a `module.mk` in the folder (a makefile
fragment) can set:

| Variable | Meaning |
|---|---|
| `MOD_SHARE` | extra source files compiled into this module, paths from the project root (helpers from `modules_src/common` or `src/core`, `.c` files too) |
| `MOD_LIBS` | libraries: the words `lexbor` and `sqlite`, or linker flags such as `-lshell32` |
| `MOD_OS` | platforms it is for (`Windows Linux macOS`); default all |
| `MOD_DEFAULT` | `no` = not part of a normal build (build it by name) |

In a `STATIC_MODULES=1` build the module sources join the program and `EPUBR_MODULE_ENTRY` registers each module at start-up,
so no table has to be kept. Source file names must be unique within one build (the makefile stops with an error if not).

Linux modules link `libstdc++` and `libgcc` statically and are built position independent (`lib/Linux/liblexbor_pic.a`,
`libsqlite3_pic.a`, built on the first `make`). Windows modules and the program link their runtime statically (`-static`), so
an install needs no extra runtime DLLs. Only `epubr_module_entry` is exported (`-fvisibility=hidden`). Every object remembers the
headers it used (`-MMD -MP`), also for lexbor, so editing a header rebuilds what depends on it. Release and debug builds have
their own object folders; the program and the modules are copied next to each other from the folder of the last build.

`include/epubr/version.h` is the single source of the version: the program, every module, the MSI and the release scripts take
it from there (`-Version`/`-v` of the scripts override it for one build and restore the file afterwards).

## Writing a module

The smallest module is a search provider (`modules_src/search_ecosia/search_ecosia.cpp`); see the wiki page **Modules** for a
walk-through of each kind. Create `modules_src/search_example/search_example.cpp`:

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

EPUBR_MODULE_ENTRY(search_example)(const EpubrHostApi* host) {
    epubr_module_init(host);
    return &INFO;
}
```

Run `make` and `epubr --modules-info`; the new module is built, listed, tested by `make test` (the module tests check every
search folder) and packaged by the release scripts.

## Source map

    src/main.cpp               start-up and the main loop
    src/app/                   application state (app.h) and the screens: home, reader, panels, library, input
    src/ui/                    widgets, text fields, the right-click menu and "search online"
    src/core/                  log, paths, hashing, fonts, covers, page counts, text editing
    src/gfx/                   font atlas, shapes, display scale (the raylib users)
    src/modules/               the loader, the folder lookup (locations.cpp) and the adapters over the module tables
    include/                   headers of the program; include/epubr/ the module interface
    modules_src/<name>/        the modules; modules_src/common/ holds what several of them share
    third_party/               raylib headers, lexbor, SQLite, miniz, stb, tinycthread, picosha2

## Tests

`make test` builds every module into one test program (static configuration) and runs `tests/v14/run.sh`: the version check,
text editing, covers, the core tests, `test_modules.cpp` (descriptors, the null platform, every search module, the store, the
format and layout modules through their C interfaces, the folder order), `test_loader.sh` (the real shared-library program against
copies of the real `modules/` folder with modules missing, damaged, too small, built for another version, shadowed, in the user
folder, and the shutdown order) and rendering. `SAN=address` / `SAN=thread` run it under a sanitizer.
`tests/fonts/run.sh` exercises embedded fonts through the format and layout modules.

## Porting to another operating system

Write `modules_src/platform_<os>/platform_<os>.cpp` implementing `EpubrPlatformApi` (copy `platform_linux.cpp` and replace
what differs: dialogs, opening a link, the settings and font folders, the crash handler) and a `module.mk` with `MOD_OS := <OS>`.
Nothing else in the program contains operating-system code, except `src/modules/loader.cpp` and `locations.cpp` (finding the
installation needs the OS before the platform module exists).

## Building modules without the program

| Command | What it does |
|---|---|
| `make module` | Compile the default modules, copy them into place and write the manifests |
| `make module MODULE=search_google` | The same for one module (also one that is only built on request) |
| `make module-clean` | Remove module objects and libraries (debug and release); `MODULE=name` for one |
| `make module-info` | List the modules found and their `module.mk` settings |
| `make mods` | Older name for `make module`. It no longer builds the program. |

None of these compiles or links the program. They respect `MODE=debug` and `-j`. A single-module build changes only that
module's entry in `epubr.manifest`. `module-clean` only removes files named after folders in `modules_src/`.

Builds run in parallel on all processors by default. `make JOBS=2` or `make -j2` uses fewer (`JOBS=1` is serial). Goals combined with a cleanup, such as `make clean build`, run one after the other.

Builds run one job per processor by default. Use `make JOBS=2` (or `-j2`) for fewer, for example if memory runs short.

Settings used for each build are recorded in `obj/`, so changing compiler flags, `MOD_LIBS` or `MOD_SHARE` rebuilds what they affect.
GNU make 4.2 or newer is needed.

## `module.mk` reference

| Setting | Values | Default |
|---|---|---|
| `MOD_OS` | any of `Windows` `Linux` `macOS` | all |
| `MOD_DEFAULT` | `yes` or `no` (built only on request) | `yes` |
| `MOD_CORE` | `yes` (installed next to the program) or `no` (in `modules/`) | `no` |
| `MOD_SHARE` | extra `.c` / `.cpp` files, paths from the project root | none |
| `MOD_LIBS` | `lexbor`, `sqlite`, linker flags, or library files | none |

A wrong value, a missing file or an unknown `MOD_` name stops the build with a message naming the module.

## Build output

Each step prints one line tagged `[APP]`, `[MODULE]`, `[LIB]`, `[TOOL]`, `[LINK]` or `[DONE]`. `make V=1` also prints the
full compiler and linker commands, and `make -s` prints only warnings and errors. Builds run in parallel by default;
`make JOBS=1` gives output in a fixed order, which helps when reading an error.

## Output folders

Release builds put `epubr`, the core libraries and `modules/` in the project folder. Debug builds (`make debug`, or
`MODE=debug`) put the same layout in `build/debug/`, so neither overwrites the other.

## Cleaning

| Command | Removes |
|---|---|
| `make clean` | objects for this platform and generated test data; the program stays |
| `make clean-output` | the program, libraries and manifests of the current mode (`MODE=debug` for the debug ones) |
| `make purge` | everything generated, for all platforms and modes, including `dist/` |
| `make module-clean` | module objects and libraries (`MODULE=name` for one) |

`lib/<platform>/liblexbor.a`, `libsqlite3.a` and `libraylib.a` are kept in the repository and no target deletes them
(a build may rewrite the first two).

Only files the build makes are removed. Your own files, such as a module you put in `modules/`, stay.

## Running the tests

`make test` (or `mingw32-make test`) works on Linux and Windows. It needs Python 3 with Pillow. On Windows it also needs
Git for Windows, whose Bash runs the scripts, and MinGW-w64 or llvm-mingw on `PATH`; rendering tests open a window
briefly. Set `SKIP_RENDER=1` to leave those out, or `BASH_EXE` if Git Bash is not found. Linux additionally needs Xvfb and
libGL for rendering.
