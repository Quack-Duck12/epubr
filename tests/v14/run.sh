#!/bin/bash
# Regression tests. Run `make` first: it builds the lexbor and SQLite libraries and the shared-library modules.
# Needs Linux, Python 3 + Pillow, a C++17 compiler; rendering also needs Xvfb and libGL.
# The unit tests run with every module built in (one program, no files to find); the loader test then checks the real
# modules folder that `make` produced. Set SKIP_RENDER=1 to omit rendering, SAN=address|thread to enable sanitizers,
# REBUILD=1 to recompile everything, or EXTRA_LIBDIR to add a library path.
# `make test` runs this with EPUBR_OBJ pointing at the objects it just built (single-executable configuration, ordinary
# dependency tracking); run on its own, the script compiles what it needs into /tmp (sources newer than their object).
set -e
cd "$(dirname "$0")"
python3 make_fixtures.py >/dev/null
P=$(cd ../..; pwd)
echo "== version (one source of truth)"
bash check_version.sh "$P"
[ -n "$SAN" ] && unset EPUBR_OBJ   # sanitizer runs need their own instrumented objects
OBJ=/tmp/epubr-v14-obj${SAN:+-$SAN}; mkdir -p "$OBJ"
# ThreadSanitizer does not know glibc's C11 thrd_create, so for SAN=thread the pthread-based emulation in tinycthread is used
TSAN_DEF=""; [ "$SAN" = thread ] && TSAN_DEF="-DTTHREAD_NO_SYSTEM_THREADS"
FLAGS="-std=c++17 -O1 -pthread -DLEXBOR_STATIC -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -DEPUBR_STATIC_MODULES $TSAN_DEF ${SAN:+-fsanitize=$SAN} -I$P/include -I$P/third_party -I$P/third_party/lexbor -I$P/third_party/sqlite -I$P/third_party/tinycthread -I$P/tests/v14"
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
                *.c) gcc -O1 -pthread $TSAN_DEF ${SAN:+-fsanitize=$SAN} -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -I$P/include -I$P/third_party/tinycthread -c "$f" -o "$o" ;;
                *) g++ $FLAGS $extra -c "$f" -o "$o" ;;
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
MODFILES=$(find "$M" -mindepth 2 -name '*.cpp' -not -path "$M/common/*" -not -path "$M/platform_win/*" | sort)
MODS=$(objs "-DEPUBR_STATIC_MODULE" $MODFILES)
LIBS="-L$P/lib/Linux -llexbor_pic -lsqlite3_pic -lpthread -ldl"
export EPUBR_PLATFORM=${EPUBR_PLATFORM:-linux}

echo "== covers (background threads; SAN=thread or SAN=address adds a sanitizer)"
python3 make_cover_fixtures.py "$PWD/generated/covers" >/dev/null
g++ $FLAGS test_covers.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o /tmp/epubr-v14-covers
/tmp/epubr-v14-covers "$PWD/generated/covers"
echo "== textedit (caret, selection, word moves, undo)"
g++ $FLAGS test_textedit.cpp $P/src/core/textedit.cpp -o /tmp/epubr-v14-textedit
/tmp/epubr-v14-textedit
echo "== core"
# Core tests do not create a window and can run when SKIP_RENDER is set.
g++ $FLAGS test_core.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o /tmp/epubr-v14-core
/tmp/epubr-v14-core
echo "== modules (descriptors, null platform, search, store, format, layout)"
g++ $FLAGS test_modules.cpp $BASE $MODS $LIBS ${SAN:+-fsanitize=$SAN} -o /tmp/epubr-v14-modules
/tmp/epubr-v14-modules "$PWD/generated/books"
echo "== loader (the shared-library program and modules, built now with make)"
# The loader test needs the real shared-library build: make it (incremental) so it can never be stale.
make -s -C "$P" MODE=release STATIC_MODULES= build >/dev/null
make -s -C "$P" MODE=release STATIC_MODULES= epubr_platform_null.so >/dev/null
bash test_loader.sh "$P"
echo "== module make targets"
bash test_make.sh "$P"
echo "== cleanup targets"
bash test_clean.sh "$P"
if [ -z "$SKIP_RENDER" ]; then
  # Rendering creates a real raylib context inside a virtual X server.
  echo "== rendering"
  GFX=$(objs "" $H/gfx/font.cpp $H/gfx/shapes.cpp $H/gfx/winscale.cpp $H/core/bookfonts.cpp $H/modules/layout_adapter.cpp)
  g++ $FLAGS test_render.cpp $BASE $MODS $GFX $LIBS ${SAN:+-fsanitize=$SAN} -L$P/lib/Linux ${EXTRA_LIBDIR:+-L$EXTRA_LIBDIR} -lraylib -lGL -lm -lrt -lX11 -o /tmp/epubr-v14-render
  xvfb-run -a -s "-screen 0 1280x1024x24" /tmp/epubr-v14-render
fi
