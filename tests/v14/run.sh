#!/bin/bash
# Focused V14 regression tests. Run `make` first to build the lexbor and SQLite libraries.
# Needs Linux, Python 3 + Pillow, a C++17 compiler; rendering also needs Xvfb and libGL.
# Set SKIP_RENDER=1 to omit rendering, SAN=address|thread to enable sanitizers, or EXTRA_LIBDIR to add a library path.
set -e
cd "$(dirname "$0")"
python3 make_fixtures.py >/dev/null
P=$(cd ../..; pwd); S=$P/src
FLAGS="-std=c++17 -O1 -DLEXBOR_STATIC -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -I$P/include -I$P/third_party/lexbor -I$P/third_party/sqlite -I$S"
# Cover loading uses asynchronous image decoding; SAN=thread selects the pthread compatibility implementation below.
echo "== covers (background threads; SAN=thread or SAN=address adds a sanitizer)"
python3 make_cover_fixtures.py /tmp/epubr-cover-fixtures >/dev/null
# ThreadSanitizer does not know glibc's C11 thrd_create, so for SAN=thread the pthread-based emulation in tinycthread is used
TSAN_DEF=""; [ "$SAN" = thread ] && TSAN_DEF="-DTTHREAD_NO_SYSTEM_THREADS"
g++ $FLAGS $TSAN_DEF ${SAN:+-fsanitize=$SAN} test_covers.cpp $S/covers.cpp $S/epub.cpp $S/imgdecode.cpp $S/log.cpp $S/pathutil.cpp -x c $S/miniz.c $P/third_party/tinycthread/tinycthread.c -x none -lpthread -o /tmp/epubr-v14-covers
/tmp/epubr-v14-covers /tmp/epubr-cover-fixtures
echo "== textedit (caret, selection, word moves, undo)"
g++ $FLAGS test_textedit.cpp $S/textedit.cpp -o /tmp/epubr-v14-textedit
/tmp/epubr-v14-textedit
echo "== core"
# Core tests do not create a window and can run when SKIP_RENDER is set.
g++ $FLAGS test_core.cpp $S/db.cpp $S/epub.cpp $S/fontlib.cpp $S/hash.cpp $S/imgdecode.cpp $S/libhash.cpp $S/pages.cpp $S/log.cpp $S/pathutil.cpp -x c $S/miniz.c $P/third_party/tinycthread/tinycthread.c -x none \
  -L$P/lib/Linux -lsqlite3 -lpthread -ldl -o /tmp/epubr-v14-core
/tmp/epubr-v14-core
if [ -z "$SKIP_RENDER" ]; then
  # Rendering creates a real raylib context inside a virtual X server.
  echo "== rendering"
  g++ $FLAGS test_render.cpp $S/font.cpp $S/doc.cpp $S/epub.cpp $S/layout.cpp $S/bookfonts.cpp $S/fontlib.cpp $S/imgdecode.cpp $S/winscale.cpp $S/shapes.cpp $S/pages.cpp $S/log.cpp $S/pathutil.cpp -x c $S/miniz.c $P/third_party/tinycthread/tinycthread.c -x none \
    -L$P/lib/Linux ${EXTRA_LIBDIR:+-L$EXTRA_LIBDIR} -llexbor -lraylib -lGL -lm -lpthread -ldl -lrt -lX11 -o /tmp/epubr-v14-render
  xvfb-run -a -s "-screen 0 1280x1024x24" /tmp/epubr-v14-render
fi
