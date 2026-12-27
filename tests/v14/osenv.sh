# What differs between the systems the test scripts run on. Sourced by the test_*.sh scripts.
case ${EPUBR_TEST_OS:-$(uname -s)} in Windows*|MINGW*|MSYS*|CYGWIN*) TOS=Windows ;; *) TOS=Linux ;; esac
if [ $TOS = Windows ]; then SO=dll; EXT=.exe; PLAT=win; OSD=Windows; XR=""; PIC=""; MODLINK="-static"
else SO=so; EXT=""; PLAT=linux; OSD=Linux; PIC="-fPIC"; MODLINK=""
     # how to run something that opens a window: a virtual X server, else the desktop's own display; GUI="" if neither
     XR=""; GUI=1
     if command -v xvfb-run >/dev/null 2>&1; then XR="xvfb-run -a"; elif [ -z "$DISPLAY$WAYLAND_DISPLAY" ]; then GUI=""; fi
fi
[ $TOS = Windows ] && GUI=1
MAKE_BIN=${EPUBR_MAKE:-make}
CXX=${CXX:-g++}
# a path the native programs understand (C:/... on Windows)
native() { if command -v cygpath >/dev/null 2>&1; then cygpath -m "$1"; else echo "$1"; fi; }
