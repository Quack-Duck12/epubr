#!/usr/bin/env bash
# The cleanup targets, on a copy of the project filled with stand-in outputs. Usage: test_clean.sh <project dir>
P=$1; T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fails=0
check() { if [ "$2" = "$3" ]; then echo "  ok:   $1"; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
source "$(dirname "$0")/osenv.sh"
( cd "$P" && cp -r makefile modules_src src include tools third_party "$T/" )
cd "$T" || exit 1
have() { for f in "$@"; do [ -e "$f" ] || { echo "missing:$f"; return; }; done; echo all; }
gone() { for f in "$@"; do [ -e "$f" ] && { echo "left:$f"; return; }; done; echo all; }
fill() {
    for f in epubr epubr_store_sqlite.so epubr.manifest modules/epubr_search_google.so modules/epubr.manifest \
             build/debug/epubr build/debug/epubr_store_sqlite.so build/debug/modules/epubr_search_google.so \
             obj/$OSD/release/a.o dist/pkg.zip tests/v14/generated/b.epub lib/Linux/liblexbor_pic.a; do mkdir -p "$(dirname $f)"; echo x > "$f"; done
    mkdir -p lib/Linux lib/Windows modules build/debug/modules
    for f in $KEPT modules/epubr_search_mine.so modules/notes.txt epubr_mine.so build/debug/modules/epubr_search_mine.so build/keep.txt; do echo mine > "$f"; done
    printf 'epubr-modules 1 0\n%064d epubr_search_gone.so\n%064d epubr_*\n' 0 0 > modules/epubr.manifest; echo x > modules/epubr_search_gone.so
}
KEPT=$(echo lib/{Linux,Windows}/{liblexbor,libsqlite3,libraylib}.a)   # committed to the repository
MINE="$KEPT modules/epubr_search_mine.so modules/notes.txt epubr_mine.so build/debug/modules/epubr_search_mine.so build/keep.txt"
mk() { "$MAKE_BIN" -s "$@" >/dev/null 2>&1; }

fill; mk clean; check "clean succeeds" "$?" 0
check "clean: intermediates removed" "$(gone obj/$OSD tests/v14/generated)" all
check "clean: program and libraries stay" "$(have epubr epubr_store_sqlite.so modules/epubr_search_google.so build/debug/epubr dist/pkg.zip)" all
check "clean: user files stay" "$(have $MINE)" all
fill; mk clean-output; check "clean-output succeeds" "$?" 0
check "clean-output: release output removed" "$(gone epubr epubr_store_sqlite.so epubr.manifest modules/epubr_search_google.so modules/epubr_search_gone.so)" all
check "clean-output: objects and debug stay" "$(have obj/$OSD/release/a.o build/debug/epubr dist/pkg.zip)" all
check "clean-output: user files stay" "$(have $MINE)" all
fill; mk clean-output MODE=debug
check "clean-output debug" "$(gone build/debug/epubr build/debug/epubr_store_sqlite.so)/$(have epubr)" all/all
fill; mk purge; check "purge succeeds" "$?" 0
check "purge: everything generated removed" "$(gone epubr modules/epubr_search_google.so modules/epubr_search_gone.so build/debug/epubr obj dist tests/v14/generated lib/Linux/liblexbor_pic.a)" all
check "purge: user files stay" "$(have $MINE)" all
rm -rf modules build epubr_mine.so; fill; rm modules/epubr_search_mine.so modules/notes.txt build/debug/modules/epubr_search_mine.so build/keep.txt; mk purge
check "purge: emptied folders are removed" "$(gone modules build)" all
mk purge; check "purge twice is fine" "$?" 0
[ $fails -eq 0 ] && echo "  cleanup tests passed"
exit $fails
