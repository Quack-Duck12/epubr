#!/bin/bash
# Embedded-font regression harness. Run `make` first to build the linked libraries.
# Needs Linux, Python 3 + fontTools, Xvfb, libGL and the fixture fonts listed in make_epubs.py.
# Use shot.sh to render an individual fixture: tests/fonts/shot.sh ./epubr tests/fonts/generated/multiple-font-families.epub out.png
set -e
cd "$(dirname "$0")"
# Generate EPUB fixtures from system fonts, then compile and run the focused lifecycle harness (modules built in).
python3 make_epubs.py
P=$(cd ../..; pwd); H=$P/src; M=$P/modules_src
OBJ=/tmp/epubr-fonttest-obj; mkdir -p "$OBJ"
FL="-std=c++17 -O1 -pthread -DLEXBOR_STATIC -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -DEPUBR_STATIC_MODULES -I$P/include -I$P/third_party -I$P/third_party/lexbor -I$P/third_party/sqlite -I$P/third_party/tinycthread"
objs() { local extra=$1; shift; for f in "$@"; do local o=$OBJ/$(basename "${f%.*}").o
    if [ ! -f "$o" ] || [ "$f" -nt "$o" ]; then case $f in *.c) gcc -O1 -pthread -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -I$P/include -I$P/third_party/tinycthread -c "$f" -o "$o" ;; *) g++ $FL $extra -c "$f" -o "$o" ;; esac; fi; echo "$o"; done; }
BASE=$(objs "" $H/core/log.cpp $H/core/pathutil.cpp $H/core/platform_util.cpp $H/core/fontlib.cpp $H/core/bookfonts.cpp $H/gfx/font.cpp \
    $H/core/hash.cpp $H/modules/modpolicy.cpp $H/modules/loader.cpp $H/modules/locations.cpp $H/modules/platform_adapter.cpp $H/modules/store_adapter.cpp $H/modules/format_adapter.cpp $H/modules/layout_adapter.cpp \
    $M/common/bookpath.cpp $M/common/chapter_flat.cpp $M/common/library_util.cpp $M/common/log_op.cpp $P/third_party/miniz/miniz.c $P/third_party/tinycthread/tinycthread.c)
MODS=$(objs "-DEPUBR_STATIC_MODULE" $M/platform_linux/platform_linux.cpp $M/platform_null/platform_null.cpp $M/store_sqlite/store_module.cpp $M/store_sqlite/db.cpp \
    $M/format_epub/format_module.cpp $M/format_epub/epub.cpp $M/format_epub/doc.cpp $M/layout_basic/layout.cpp $M/layout_basic/layout_module.cpp \
    $M/search_ecosia/search_ecosia.cpp $M/search_wiktionary/search_wiktionary.cpp)
g++ $FL fonttest.cpp $BASE $MODS -L$P/lib/Linux ${EXTRA_LIBDIR:+-L$EXTRA_LIBDIR} -llexbor_pic -lsqlite3_pic -lraylib -lGL -lm -lpthread -ldl -lrt -lX11 -o /tmp/epubr-fonttest
xvfb-run -a -s "-screen 0 1280x1024x24" /tmp/epubr-fonttest
