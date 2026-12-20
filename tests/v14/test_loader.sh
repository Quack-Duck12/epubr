#!/bin/bash
# The module loader against the real files: usage test_loader.sh <project dir>. Needs the program and its modules folder
# from `make` (a shared-library build); skipped otherwise.
P=${1:-$(cd ../..; pwd)}
EXE=$P/epubr; MODS=$P/modules
if [ ! -x "$EXE" ] || [ ! -d "$MODS" ] || ! ls "$MODS"/epubr_store_* >/dev/null 2>&1; then echo "  skipped: run plain \`make\` first (shared modules build)"; exit 0; fi
fails=0
check() { if [ "$2" = "$3" ]; then :; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
has() { if echo "$2" | grep -q -- "$3"; then :; else echo "  FAIL: $1 (no '$3' in output)"; fails=$((fails+1)); fi; }
T=$(mktemp -d); mkdir -p "$T/modules" "$T/home"
cp "$EXE" "$T/epubr"; cp "$MODS"/*.so "$T/modules/"
run() { (cd "$T" && HOME="$T/home" XDG_CONFIG_HOME="$T/home" "$@"); }

out=$(run ./epubr --modules-info); has "all modules load" "$out" "store_sqlite"; has "lists the platform" "$out" "platform_linux"
check "exit code of --modules-info" "$?" "0"

# a missing optional module is fine
rm "$T/modules"/epubr_search_*; out=$(run ./epubr --modules-info); check "starts without search modules" "$?" "0"; has "still lists the store" "$out" "store_sqlite"
cp "$MODS"/epubr_search_*.so "$T/modules/"

# a missing required module stops the program with a message
mv "$T/modules/epubr_store_sqlite.so" "$T/"; out=$(run ./epubr --modules-info 2>&1); rc=$?
check "missing store: exit code" "$rc" "1"; has "missing store: says which" "$out" "store"; mv "$T/epubr_store_sqlite.so" "$T/modules/"
mv "$T/modules/epubr_platform_linux.so" "$T/"; out=$(run ./epubr --modules-info 2>&1); rc=$?
check "missing platform: exit code" "$rc" "1"; has "missing platform: says which" "$out" "platform module"; mv "$T/epubr_platform_linux.so" "$T/modules/"

# a damaged file, and a module built for another interface version, are refused and logged but do not stop the program
head -c 3000 /dev/urandom > "$T/modules/epubr_bogus.so"
cat > "$T/badabi.cpp" <<'CPP'
#include "epubr/abi.h"
static const EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), 99, 0, 1, "search_future", EPUBR_KIND_SEARCH, "0", (const void*)&INFO, nullptr};
extern "C" EPUBR_EXPORT const EpubrModuleInfo* epubr_module_entry(const EpubrHostApi*) { return &INFO; }
CPP
g++ -shared -fPIC -I"$P/include" "$T/badabi.cpp" -o "$T/modules/epubr_search_future.so"
out=$(run ./epubr --modules-info 2>&1); check "starts with bad modules around" "$?" "0"
if echo "$out" | grep -q "search_future"; then echo "  FAIL: a module with another interface version was accepted"; fails=$((fails+1)); fi
log=$(cat "$T/home/epubr/epubr.log" 2>/dev/null)
has "log names the damaged file" "$log" "epubr_bogus.so"; has "log explains the version problem" "$log" "interface 99"
rm "$T/modules/epubr_bogus.so" "$T/modules/epubr_search_future.so"

# the user's own modules folder: ignored unless enabled, and only search/format modules are accepted there
mkdir -p "$T/home/epubr/modules"; cp "$MODS"/epubr_search_wiktionary.so "$T/home/epubr/modules/epubr_search_mine.so" 2>/dev/null
rm "$T/modules/epubr_search_wiktionary.so"
out=$(run ./epubr --modules-info); if echo "$out" | grep -q "wiktionary"; then echo "  FAIL: user folder used without being enabled"; fails=$((fails+1)); fi
touch "$T/home/epubr/allow_user_modules"; out=$(run ./epubr --modules-info); has "user folder used when enabled" "$out" "user folder"
cp "$MODS"/epubr_store_sqlite.so "$T/home/epubr/modules/epubr_store_evil.so"; out=$(run ./epubr --modules-info 2>&1)
if echo "$out" | grep -q "store_sqlite.*user folder"; then echo "  FAIL: a store module was accepted from the user folder"; fails=$((fails+1)); fi
rm -rf "$T"
[ $fails -eq 0 ] && echo "  loader tests passed" || { echo "  $fails loader check(s) failed"; exit 1; }
