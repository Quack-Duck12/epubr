#!/bin/bash
# The module loader against the real files: usage test_loader.sh <project dir>. Needs the program and its modules folder
# from `make` (a shared-library build); skipped otherwise. Test modules are compiled on the fly.
P=${1:-$(cd ../..; pwd)}
EXE=$P/epubr; MODS=$P/modules
if [ ! -x "$EXE" ] || [ ! -d "$MODS" ] || ! ls "$MODS"/epubr_store_* >/dev/null 2>&1; then echo "  skipped: run plain \`make\` first (shared modules build)"; exit 0; fi
fails=0
has() { if echo "$2" | grep -q -- "$3"; then :; else echo "  FAIL: $1 (no '$3' in output)"; fails=$((fails+1)); fi; }
lacks() { if echo "$2" | grep -q -- "$3"; then echo "  FAIL: $1 ('$3' found in output)"; fails=$((fails+1)); fi; }
check() { if [ "$2" = "$3" ]; then :; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
fresh() { rm -rf "$T/modules" "$T/home" "$T/xdg" "$T/sys"; mkdir -p "$T/modules" "$T/home" "$T/xdg"; cp "$EXE" "$T/epubr"; cp "$MODS"/*.so "$T/modules/"; : > "$T/down.log"; }
run() { (cd "$T" && HOME="$T/home" XDG_CONFIG_HOME="$T/home" XDG_DATA_HOME="$T/xdg" EPUBR_TEST_SHUTDOWN_LOG="$T/down.log" "$@"); }
log() { cat "$T/home/epubr/epubr.log" 2>/dev/null; }

# A tiny search module built from one template. -D flags choose what is wrong with it.
#   NAME      module name (and shutdown log line)     VERSION_S  build string (default: this program's)     ABI_MAJOR_N  interface version
#   NULLFN    build_url is missing                    SMALLAPI   interface table too small      SMALLDESC  descriptor too small
#   OLDDESC   descriptor advertises a size that ends before the optional shutdown field (shutdown is set but must not be called)
cat > "$T/mod.cpp" <<'CPP'
#include <cstdio>
#include <cstdlib>
#include "epubr/abi.h"
#include "epubr/mod_search.h"
static size_t build(const char*, char*, size_t) { return 0; }
static void down() { const char* f = getenv("EPUBR_TEST_SHUTDOWN_LOG"); if (f) { FILE* x = fopen(f, "a"); if (x) { fprintf(x, "%s\n", NAME); fclose(x); } } }
#if defined(NULLFN)
static EpubrSearchApi API = {sizeof(EpubrSearchApi), "t", "T", "web", nullptr};
#elif defined(SMALLAPI)
static unsigned API[2] = {8, 0};
#else
static EpubrSearchApi API = {sizeof(EpubrSearchApi), NAME, "Test", "web", build};
#endif
#ifndef VERSION_S
#define VERSION_S EPUBR_VERSION
#endif
#ifndef ABI_MAJOR_N
#define ABI_MAJOR_N EPUBR_ABI_MAJOR
#endif
static EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), ABI_MAJOR_N, EPUBR_ABI_MINOR, 1, "search_" NAME, EPUBR_KIND_SEARCH, VERSION_S, (const void*)&API, down};
extern "C" EPUBR_EXPORT const EpubrModuleInfo* epubr_module_entry(const EpubrHostApi*) {
#if defined(SMALLDESC)
    INFO.struct_size = 20;
#elif defined(OLDDESC)
    INFO.struct_size = EPUBR_FIELD_END(EpubrModuleInfo, api);
#endif
    return &INFO;
}
CPP
mkmod() {   # mkmod <file name stem> <name> [defines...] -> $T/out/epubr_<stem>.so
    local stem=$1 name=$2; shift 2
    mkdir -p "$T/out"
    g++ -shared -fPIC -I"$P/include" -DNAME="\"$name\"" "$@" "$T/mod.cpp" -o "$T/out/epubr_$stem.so" 2>"$T/cc.err" || { echo "  FAIL: could not build test module $stem"; cat "$T/cc.err"; fails=$((fails+1)); }
}

echo "  [1] normal start"
fresh; out=$(run ./epubr --modules-info); rc=$?
check "exit code" "$rc" "0"; has "store" "$out" "store_sqlite"; has "platform" "$out" "platform_linux"; has "every kind of module is listed" "$out" "search_google"
has "origin shown" "$out" "\[local\]"; has "search order shown in the log" "$(log)" "Module search order"

echo "  [2] required and optional modules"
fresh; rm "$T/modules"/epubr_search_*; run ./epubr --modules-info >/dev/null; check "starts without search modules" "$?" "0"
fresh; mv "$T/modules/epubr_store_sqlite.so" "$T/"; out=$(run ./epubr --modules-info 2>&1); rc=$?
check "missing store: exit code" "$rc" "1"; has "missing store: says which" "$out" "store"; has "missing store: lists where it looked" "$out" "(local)"
fresh; mv "$T/modules/epubr_platform_linux.so" "$T/"; out=$(run ./epubr --modules-info 2>&1); rc=$?
check "missing platform: exit code" "$rc" "1"; has "missing platform: says which" "$out" "platform module"

echo "  [3] damaged and incompatible modules are refused and logged"
fresh; head -c 3000 /dev/urandom > "$T/modules/epubr_bogus.so"
mkmod abi99 abi99 -DABI_MAJOR_N=99u
mkmod smalldesc smalldesc -DSMALLDESC; mkmod smallapi smallapi -DSMALLAPI; mkmod nullfn nullfn -DNULLFN
cp "$T/out/epubr_abi99.so" "$T/out/epubr_smalldesc.so" "$T/out/epubr_smallapi.so" "$T/out/epubr_nullfn.so" "$T/modules/"
out=$(run ./epubr --modules-info 2>&1); check "starts with bad modules around" "$?" "0"
for n in abi99 smalldesc smallapi nullfn; do lacks "module $n must not be accepted" "$out" "search_$n"; done
L=$(log)
has "log names the damaged file" "$L" "epubr_bogus.so"; has "log explains the version problem" "$L" "interface 99"
has "log explains the small descriptor" "$L" "descriptor is 20 bytes"; has "log explains the small table" "$L" "interface table is 8 bytes"
has "log names the missing function" "$L" "build_url is missing"
check "no refused module was shut down" "$(wc -l < "$T/down.log")" "0"

echo "  [4] shutdown: newest first, once each, also when start-up fails, never for a refused module or an old descriptor"
fresh; mkmod a a; mkmod b b; mkmod c c; mkmod old old -DOLDDESC
cp "$T/out/epubr_a.so" "$T/out/epubr_b.so" "$T/out/epubr_c.so" "$T/out/epubr_old.so" "$T/modules/"
out=$(run ./epubr --modules-info); has "old descriptor module is still accepted" "$out" "search_old"
check "shutdown order" "$(tr '\n' ' ' < "$T/down.log")" "c b a "
: > "$T/down.log"; mv "$T/modules/epubr_store_sqlite.so" "$T/"; run ./epubr --modules-info >/dev/null 2>&1; check "failed start-up exit code" "$?" "1"
check "modules that did load are shut down on a failed start-up" "$(tr '\n' ' ' < "$T/down.log")" "c b a "

echo "  [5] local first: a copy next to the program wins; an installed copy must match the program's version"
UD="$T/xdg/epubr/modules"
fresh; mkdir -p "$UD"; rm "$T/modules/epubr_search_wiktionary.so"
cp "$MODS/epubr_search_wiktionary.so" "$UD/"                       # same build, per-user install: used when the local folder lacks it
out=$(run ./epubr --modules-info); has "per-user copy used when nothing is next to the program" "$out" "search_wiktionary.*\[user\]"
fresh; mkdir -p "$UD"; cp "$MODS/epubr_search_wiktionary.so" "$UD/"
out=$(run ./epubr --modules-info); has "local copy wins over the per-user one" "$out" "search_wiktionary.*\[local\]"; has "the shadowed copy is reported" "$out" "shadowed"
fresh; mkdir -p "$UD"; rm "$T/modules/epubr_search_wiktionary.so"
mkmod search_wiktionary wiktionary -DVERSION_S='"0.0.1"'; cp "$T/out/epubr_search_wiktionary.so" "$UD/"
out=$(run ./epubr --modules-info 2>&1); lacks "an installed copy of another version is not mixed in" "$out" "search  search_wiktionary  v"; has "the refusal is reported" "$out" "built for epubr 0.0.1"; has "and the log says why" "$(log)" "built for epubr 0.0.1"

echo "  [6] the user's plug-in folder: off unless enabled; search and format modules only"
fresh; mkdir -p "$T/home/epubr/modules"; rm "$T/modules/epubr_search_wiktionary.so"; cp "$MODS/epubr_search_wiktionary.so" "$T/home/epubr/modules/epubr_search_mine.so"
out=$(run ./epubr --modules-info); lacks "plug-in folder ignored while not enabled" "$out" "wiktionary"
touch "$T/home/epubr/allow_user_modules"; out=$(run ./epubr --modules-info); has "plug-in folder used when enabled" "$out" "\[plugins\]"
cp "$MODS/epubr_store_sqlite.so" "$T/home/epubr/modules/epubr_store_evil.so"; run ./epubr --modules-info >/dev/null 2>&1
has "a store module is refused there" "$(log)" "a user folder may only hold search and format modules"

echo "  [7] EPUBR_MODULE_DIR is searched first"
fresh; mkmod search_ecosia override -DVERSION_S='"0.0.1"'; mkdir -p "$T/ovr"; cp "$T/out/epubr_search_ecosia.so" "$T/ovr/"
out=$(cd "$T" && HOME="$T/home" XDG_CONFIG_HOME="$T/home" XDG_DATA_HOME="$T/xdg" EPUBR_MODULE_DIR="$T/ovr" ./epubr --modules-info 2>&1)
has "the override is first in the search order" "$(log)" "Module search order: override"

[ $fails -eq 0 ] && echo "  loader tests passed" || { echo "  $fails loader check(s) failed"; exit 1; }
