#!/bin/bash
# Regression tests. Run `make` first: it builds the lexbor and SQLite libraries and the shared-library modules.
# Needs Python 3 + Pillow and a C++17 compiler. Linux: rendering also needs Xvfb and libGL. Windows: Git Bash + MinGW-w64.
# The unit tests run with every module built in (one program, no files to find); the loader test then checks the real
# modules folder that `make` produced. Set SKIP_RENDER=1 to omit rendering, SAN=address|thread to enable sanitizers,
# REBUILD=1 to recompile everything, or EXTRA_LIBDIR to add a library path.
# `make test` runs this with EPUBR_OBJ pointing at the objects it just built (single-executable configuration, ordinary
# dependency tracking); run on its own, the script compiles what it needs into /tmp (sources newer than their object).
set -e
cd "$(dirname "$0")"
# ---- the system the tests run on. On Windows: Git Bash (or MSYS2) with MinGW-w64 / llvm-mingw and Python on PATH.
# EPUBR_TEST_OS=Windows CXX=x86_64-w64-mingw32-g++-posix CC=... RUNNER=wine runs the Windows tests from Linux.
case ${EPUBR_TEST_OS:-$(uname -s)} in Windows*|MINGW*|MSYS*|CYGWIN*) TOS=Windows ;; *) TOS=Linux ;; esac
CC=${CC:-gcc}; CXX=${CXX:-g++}; [ "$CC" = cc ] && CC=gcc
PY=${PYTHON:-}
if [ -z "$PY" ]; then   # "python3" on Windows is often only the Microsoft Store stub, so try it before using it
    for c in python3 python py; do if "$c" -c "import PIL" >/dev/null 2>&1; then PY=$c; break; fi; done
fi
[ -n "$PY" ] || { echo "tests need Python 3 with Pillow (pip install pillow)" >&2; exit 2; }
if [ $TOS = Windows ]; then
    EXE=.exe; PLAT=win; OTHER=platform_linux; SYSFLAGS=""
    # native programs need a Windows-style path (C:/...), not Git Bash's /tmp
    TMPD=$(mktemp -d); command -v cygpath >/dev/null && TMPD=$(cygpath -m "$TMPD")
else
    EXE=""; PLAT=linux; OTHER=platform_win; SYSFLAGS="-pthread"; TMPD=/tmp
fi
export EPUBR_TEST_TMP=$TMPD CC CXX
export PYTHONUTF8=1   # the fixture scripts write non-ASCII text; Windows would otherwise use its code page
MAKE_BIN=${EPUBR_MAKE:-make}
run() { $RUNNER "$@"; }
$PY make_fixtures.py >/dev/null
P=$(cd ../..; pwd); command -v cygpath >/dev/null && P=$(cygpath -m "$P")
echo "== version (one source of truth)"
bash check_version.sh "$P"
[ -n "$SAN" ] && unset EPUBR_OBJ   # sanitizer runs need their own instrumented objects
OBJ=$TMPD/epubr-v14-obj${SAN:+-$SAN}; mkdir -p "$OBJ"
# ThreadSanitizer does not know glibc's C11 thrd_create, so for SAN=thread the pthread-based emulation in tinycthread is used
TSAN_DEF=""; [ "$SAN" = thread ] && TSAN_DEF="-DTTHREAD_NO_SYSTEM_THREADS"
FLAGS="-std=c++17 -O1 $SYSFLAGS -DLEXBOR_STATIC -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -DEPUBR_STATIC_MODULES $TSAN_DEF ${SAN:+-fsanitize=$SAN} -I$P/include -I$P/third_party -I$P/third_party/lexbor -I$P/third_party/sqlite -I$P/third_party/tinycthread -I$P/tests/v14"
# compile (only what changed) the given sources, with extra flags first; prints the object paths
objs() {
    local extra=$1; shift
    for f in "$@"; do
        if [ -n "$EPUBR_OBJ" ]; then   # `make test`: use the object make built
            local mo=$EPUBR_OBJ/$(basename "${f%.*}").o
            [ -f "$mo" ] || { echo "missing object $mo (run make test)" >&2; exit 2; }
            echo "$mo"; continue
        fi
        local o=$OBJ/$(basename "${f%.*}").o
        if [ -n "$REBUILD" ] || [ ! -f "$o" ] || [ "$f" -nt "$o" ]; then
            case $f in
                *.c) $CC -O1 $SYSFLAGS -D_LARGEFILE64_SOURCE=1 $TSAN_DEF ${SAN:+-fsanitize=$SAN} -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -I$P/include -I$P/third_party/tinycthread -c "$f" -o "$o" ;;
                *) $CXX $FLAGS $extra -c "$f" -o "$o" ;;
            esac
        fi
        echo "$o"
    done
}
H=$P/src; M=$P/modules_src
BASE=$(objs "" $H/core/log.cpp $H/core/pathutil.cpp $H/core/platform_util.cpp $H/core/hash.cpp $H/core/fontlib.cpp $H/core/imgdecode.cpp $H/core/libhash.cpp $H/core/pages.cpp $H/core/covers.cpp \
    $H/modules/loader.cpp $H/modules/modpolicy.cpp $H/modules/locations.cpp $H/modules/platform_adapter.cpp $H/modules/store_adapter.cpp $H/modules/format_adapter.cpp \
    $M/common/bookpath.cpp $M/common/chapter_flat.cpp $M/common/library_util.cpp $M/common/log_op.cpp $P/third_party/miniz/miniz.c $P/third_party/tinycthread/tinycthread.c)
# every module folder under modules_src/ (what the makefile discovers), minus the Windows-only one: nothing to list by hand
MODFILES=$(find "$M" -mindepth 2 -name '*.cpp' -not -path "$M/common/*" -not -path "$M/$OTHER/*" | sort)
MODS=$(objs "-DEPUBR_STATIC_MODULE" $MODFILES)
if [ $TOS = Windows ]; then
    LIBS="-L$P/lib/Windows -llexbor -lsqlite3 -lcomdlg32 -lshell32 -lole32 -static"
else
    LIBS="-L$P/lib/Linux -llexbor_pic -lsqlite3_pic -lpthread -ldl"
fi
export EPUBR_PLATFORM=${EPUBR_PLATFORM:-$PLAT}

echo "== covers (background threads; SAN=thread or SAN=address adds a sanitizer)"
$PY make_cover_fixtures.py "$PWD/generated/covers" >/dev/null
$CXX $FLAGS test_covers.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o "$TMPD/epubr-v14-covers$EXE"
run "$TMPD/epubr-v14-covers$EXE" "$PWD/generated/covers"
echo "== textedit (caret, selection, word moves, undo)"
$CXX $FLAGS test_textedit.cpp $P/src/core/textedit.cpp -o "$TMPD/epubr-v14-textedit$EXE"
run "$TMPD/epubr-v14-textedit$EXE"
echo "== core"
# Core tests do not create a window and can run when SKIP_RENDER is set.
$CXX $FLAGS test_core.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o "$TMPD/epubr-v14-core$EXE"
run "$TMPD/epubr-v14-core$EXE"
echo "== modules (descriptors, null platform, search, store, format, layout)"
$CXX $FLAGS test_modules.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o "$TMPD/epubr-v14-modules$EXE"
run "$TMPD/epubr-v14-modules$EXE" "$PWD/generated/books"
echo "== loader (the shared-library program and modules, built now with make)"
# The loader test needs the real shared-library build: make it (incremental) so it can never be stale.
"$MAKE_BIN" -s -C "$P" MODE=release STATIC_MODULES= build >/dev/null
"$MAKE_BIN" -s -C "$P" MODE=release STATIC_MODULES= epubr_platform_null.$([ $TOS = Windows ] && echo dll || echo so) >/dev/null
bash test_loader.sh "$P"
echo "== module make targets"
bash test_make.sh "$P"
echo "== cleanup targets"
bash test_clean.sh "$P"
if [ -z "$SKIP_RENDER" ] && [ $TOS = Linux ] && ! command -v xvfb-run >/dev/null 2>&1 && [ -z "$DISPLAY$WAYLAND_DISPLAY" ]; then
  echo "== rendering skipped: needs a display or xvfb-run (sudo apt install xvfb)"
elif [ -z "$SKIP_RENDER" ]; then
  # Rendering creates a real raylib context: a window on Windows, a virtual X server on Linux.
  echo "== rendering"
  GFX=$(objs "" $H/gfx/font.cpp $H/gfx/shapes.cpp $H/gfx/winscale.cpp $H/core/bookfonts.cpp $H/modules/layout_adapter.cpp)
  if [ $TOS = Windows ]; then GLIBS="-lraylib -lopengl32 -lgdi32 -lwinmm -lshell32"; XRUN=""
  else GLIBS="-lraylib -lGL -lm -lrt -lX11"; XRUN=""; command -v xvfb-run >/dev/null 2>&1 && XRUN='xvfb-run -a -s "-screen 0 1280x1024x24"'; fi
  $CXX $FLAGS test_render.cpp $BASE $MODS $GFX ${SAN:+-fsanitize=$SAN} ${EXTRA_LIBDIR:+-L$EXTRA_LIBDIR} $GLIBS $LIBS -o "$TMPD/epubr-v14-render$EXE"
  eval "$XRUN \$RUNNER \"$TMPD/epubr-v14-render$EXE\""
fi
