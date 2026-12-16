#!/bin/bash
# Embedded-font regression harness. Run `make` first to build the linked libraries.
# Needs Linux, Python 3 + fontTools, Xvfb, libGL and the fixture fonts listed in make_epubs.py.
# Use shot.sh to render an individual fixture: tests/fonts/shot.sh ./epubr tests/fonts/epubs/t3-multi.epub out.png
set -e
cd "$(dirname "$0")"
# Generate EPUB fixtures from system fonts, then compile and run the focused lifecycle harness.
python3 make_epubs.py
P=$(cd ../..; pwd); S=$P/src
g++ -std=c++17 -O1 -DLEXBOR_STATIC -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -I$P/include -I$P/third_party/lexbor -I$S \
  fonttest.cpp $S/font.cpp $S/doc.cpp $S/epub.cpp $S/layout.cpp $S/bookfonts.cpp $S/fontlib.cpp $S/log.cpp $S/pathutil.cpp -x c $S/miniz.c $P/third_party/tinycthread/tinycthread.c -x none \
  -L$P/lib/Linux ${EXTRA_LIBDIR:+-L$EXTRA_LIBDIR} -llexbor -lraylib -lGL -lm -lpthread -ldl -lrt -lX11 -o /tmp/epubr-fonttest
xvfb-run -a -s "-screen 0 1280x1024x24" /tmp/epubr-fonttest
