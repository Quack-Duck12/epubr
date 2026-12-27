#!/bin/bash
# The module loader against the real files: usage test_loader.sh <project dir>. Needs the program and its modules folder
# from `make` (a shared-library build); skipped otherwise. Test modules are compiled on the fly.
P=${1:-$(cd ../..; pwd)}
source "$(dirname "$0")/osenv.sh"
export EPUBR_NO_DIALOG=1   # a fatal error must not open a message box and wait
EXE=$P/epubr$EXT; MODS=$P/modules   # core libraries are in $P, optional modules in $MODS
if [ ! -x "$EXE" ] || [ ! -d "$MODS" ] || ! ls "$P"/epubr_store_* >/dev/null 2>&1; then echo "  skipped: run plain \`make\` first (shared modules build)"; exit 0; fi
fails=0
has() { if echo "$2" | grep -q -- "$3"; then :; else echo "  FAIL: $1 (no '$3' in output)"; fails=$((fails+1)); fi; }
lacks() { if echo "$2" | grep -q -- "$3"; then echo "  FAIL: $1 ('$3' found in output)"; fails=$((fails+1)); fi; }
check() { if [ "$2" = "$3" ]; then :; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
T=$(native "$(mktemp -d)"); trap 'rm -rf "$T"' EXIT
fresh() { rm -rf "$T/modules" "$T/gone" "$T"/epubr_*.$SO "$T/home" "$T/xdg" "$T/sys"; mkdir -p "$T/modules" "$T/home" "$T/xdg" "$T/gone"; cp "$EXE" "$T/epubr$EXT"; cp "$MODS"/*.$SO "$MODS"/epubr.manifest "$T/modules/"; cp "$P"/epubr_*.$SO "$P"/epubr.manifest "$T/"; : > "$T/down.log"; }
# config and per-user folders are redirected into $T on both systems
run() { (cd "$T" && set -o pipefail && HOME="$T/home" XDG_CONFIG_HOME="$T/home" XDG_DATA_HOME="$T/xdg" APPDATA="$T/home" LOCALAPPDATA="$T/xdg" EPUBR_TEST_SHUTDOWN_LOG="$T/down.log" "$@" | tr -d '\r'); }
log() { tr -d '\r' 2>/dev/null < "$T/home/epubr/epubr.log"; }
ran() { tr -d '\r' < "$T/down.log" | tr '\n' ' '; }
# record every module now in a folder as shipped (what the build and the installers do)
record() { local d=${1:-$T/modules}; "$EXE" --write-module-manifest "$d" $(cd "$d" && ls epubr_*.$SO); }

# A tiny search module built from one template. -D flags choose what is wrong with it.
#   NAME      module name (and shutdown log line)     VERSION_S  build string (default: this program's)     ABI_MAJOR_N  interface version
#   NULLFN    build_url is missing                    SMALLAPI   interface table too small      SMALLDESC  descriptor too small
#   OLDDESC   descriptor advertises a size that ends before the optional shutdown field (shutdown is set but must not be called)
cat > "$T/mod.cpp" <<'CPP'
#include <cstdio>
#include <cstdlib>
#include "epubr/abi.h"
#include "epubr/mod_search.h"
#ifdef USEDEP
extern "C" __declspec(dllimport) int dep_value();
static size_t build(const char*, char*, size_t) { return (size_t)dep_value(); }
#else
static size_t build(const char*, char*, size_t) { return 0; }
#endif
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
#ifndef INIT_RC
#define INIT_RC 0
#endif
#ifndef DEP_FLAGS
#define DEP_FLAGS 0
#endif
#ifndef DEP_MIN
#define DEP_MIN 0
#endif
#ifndef ABI_MAJOR_N
#define ABI_MAJOR_N EPUBR_ABI_MAJOR
#endif
static void note(const char* what) { const char* f = getenv("EPUBR_TEST_SHUTDOWN_LOG"); if (f) { FILE* x = fopen(f, "a"); if (x) { fprintf(x, "%s%s\n", what, NAME); fclose(x); } } }
#ifdef LIFECYCLE
static int init() { note("init-"); return INIT_RC; }
static int downChecked() { note(""); return 7; }
#endif
#ifdef DEP
static const EpubrModuleDep DEPS[] = {{DEP, DEP_FLAGS, DEP_MIN, 0}};
#endif
static EpubrModuleInfo INFO = {sizeof(EpubrModuleInfo), ABI_MAJOR_N, EPUBR_ABI_MINOR, 1, "search_" NAME, EPUBR_KIND_SEARCH, VERSION_S, (const void*)&API, down,
#ifdef LIFECYCLE
    init, downChecked,
#else
    nullptr, nullptr,
#endif
#ifdef DEP
    DEPS, 1};
#else
    nullptr, 0};
#endif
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
    $CXX -shared $PIC $MODLINK -I"$P/include" -DNAME="\"$name\"" "$@" "$T/mod.cpp" -o "$T/out/epubr_$stem.$SO" 2>"$T/cc.err" || { echo "  FAIL: could not build test module $stem"; cat "$T/cc.err"; fails=$((fails+1)); }
}

echo "  [1] normal start"
fresh; out=$(run ./epubr$EXT --modules-info); rc=$?
check "exit code" "$rc" "0"; has "store" "$out" "store_sqlite"; has "platform" "$out" "platform_$PLAT"; has "every kind of module is listed" "$out" "search_google"
has "origin shown" "$out" "\[local\]"; has "search order shown in the log" "$(log)" "Module search order"

echo "  [2] required and optional modules"
fresh; rm "$T/modules"/epubr_search_*; run ./epubr$EXT --modules-info >/dev/null; check "starts without search modules" "$?" "0"
fresh; mv "$T/epubr_store_sqlite.$SO" "$T/gone/"; out=$(run ./epubr$EXT --modules-info 2>&1); rc=$?
check "missing store: exit code" "$rc" "1"; has "missing store: says which" "$out" "store"; has "missing store: lists where it looked" "$out" "(local)"
fresh; mv "$T/epubr_platform_$PLAT.$SO" "$T/gone/"; out=$(run ./epubr$EXT --modules-info 2>&1); rc=$?
check "missing platform: exit code" "$rc" "1"; has "missing platform: says which" "$out" "platform module"

echo "  [3] damaged and incompatible modules are refused and logged"
fresh; head -c 3000 /dev/urandom > "$T/modules/epubr_bogus.$SO"
mkmod abi99 abi99 -DABI_MAJOR_N=99u
mkmod smalldesc smalldesc -DSMALLDESC; mkmod smallapi smallapi -DSMALLAPI; mkmod nullfn nullfn -DNULLFN
cp "$T/out/epubr_abi99.$SO" "$T/out/epubr_smalldesc.$SO" "$T/out/epubr_smallapi.$SO" "$T/out/epubr_nullfn.$SO" "$T/modules/"; record
out=$(run ./epubr$EXT --modules-info 2>&1); check "starts with bad modules around" "$?" "0"
for n in abi99 smalldesc smallapi nullfn; do lacks "module $n must not be accepted" "$out" "search_$n"; done
L=$(log)
has "log names the damaged file" "$L" "epubr_bogus.$SO"; has "log explains the version problem" "$L" "interface 99"
has "log explains the small descriptor" "$L" "descriptor is 20 bytes"; has "log explains the small table" "$L" "interface table is 8 bytes"
has "log names the missing function" "$L" "build_url is missing"
check "no refused module was shut down" "$(wc -l < "$T/down.log")" "0"

echo "  [4] shutdown: newest first, once each, also when start-up fails, never for a refused module or an old descriptor"
fresh; mkmod a a; mkmod b b; mkmod c c; mkmod old old -DOLDDESC
cp "$T/out/epubr_a.$SO" "$T/out/epubr_b.$SO" "$T/out/epubr_c.$SO" "$T/out/epubr_old.$SO" "$T/modules/"; record
out=$(run ./epubr$EXT --modules-info); has "old descriptor module is still accepted" "$out" "search_old"
check "shutdown order" "$(ran)" "c b a "
: > "$T/down.log"; mv "$T/epubr_store_sqlite.$SO" "$T/gone/"; run ./epubr$EXT --modules-info >/dev/null 2>&1; check "failed start-up exit code" "$?" "1"
check "modules that did load are shut down on a failed start-up" "$(ran)" "c b a "

echo "  [5] local first: a copy next to the program wins; an installed copy must match the program's version"
UD="$T/xdg/epubr/modules"
fresh; mkdir -p "$UD"; rm "$T/modules/epubr_search_wiktionary.$SO"
cp "$MODS/epubr_search_wiktionary.$SO" "$UD/"                       # same build, per-user install: used when the local folder lacks it
record "$UD"
out=$(run ./epubr$EXT --modules-info); has "per-user copy used when nothing is next to the program" "$out" "search_wiktionary.*\[user\]"
fresh; mkdir -p "$UD"; cp "$MODS/epubr_search_wiktionary.$SO" "$UD/"; record "$UD"
out=$(run ./epubr$EXT --modules-info); has "local copy wins over the per-user one" "$out" "search_wiktionary.*\[local\]"; has "the shadowed copy is reported" "$out" "shadowed"
fresh; mkdir -p "$UD"; rm "$T/modules/epubr_search_wiktionary.$SO"
mkmod search_wiktionary wiktionary -DVERSION_S='"0.0.1"'; cp "$T/out/epubr_search_wiktionary.$SO" "$UD/"; record "$UD"
out=$(run ./epubr$EXT --modules-info 2>&1); lacks "an installed copy of another version is not mixed in" "$out" "search  search_wiktionary  v"; has "the refusal is reported" "$out" "built for epubr 0.0.1"; has "and the log says why" "$(log)" "built for epubr 0.0.1"

echo "  [6] the user's plug-in folder: off unless enabled; search and format modules only"
fresh; mkdir -p "$T/home/epubr/modules"; rm "$T/modules/epubr_search_wiktionary.$SO"; cp "$MODS/epubr_search_wiktionary.$SO" "$T/home/epubr/modules/epubr_search_mine.$SO"
out=$(run ./epubr$EXT --modules-info); lacks "plug-in folder ignored while not enabled" "$out" "wiktionary"
touch "$T/home/epubr/allow_user_modules"; out=$(run ./epubr$EXT --modules-info); has "plug-in needs approval" "$out" "not used: search_mine: it needs your approval (external)"
if [ -n "$GUI" ]; then
cp "$P/epubr_store_sqlite.$SO" "$T/home/epubr/modules/epubr_store_evil.$SO"; EPUBR_PLATFORM=null EPUBR_TEST_CONFIG="$T/home/epubr" EPUBR_TEST_WARNING=continue run $XR ./epubr$EXT --shot s.png >/dev/null 2>&1
has "a store module is refused there" "$(log)" "a user folder may only hold search and format modules"
else echo "  skipped: the user-folder store check needs a display or xvfb-run"; fi

echo "  [7] EPUBR_MODULE_DIR is searched first"
fresh; mkmod search_ecosia override -DVERSION_S='"0.0.1"'; mkdir -p "$T/ovr"; cp "$T/out/epubr_search_ecosia.$SO" "$T/ovr/"
out=$(cd "$T" && HOME="$T/home" XDG_CONFIG_HOME="$T/home" XDG_DATA_HOME="$T/xdg" APPDATA="$T/home" LOCALAPPDATA="$T/xdg" EPUBR_MODULE_DIR="$T/ovr" ./epubr$EXT --modules-info 2>&1)
has "the override is first in the search order" "$(log)" "Module search order: override"

echo "  [8] modules that are not shipped are not opened without approval"
# the null platform answers the dialog; a run that is not --modules-info is interactive
ask() { local a=$1; shift; (cd "$T" && HOME="$T/home" XDG_DATA_HOME="$T/xdg" APPDATA="$T/home" LOCALAPPDATA="$T/xdg" EPUBR_PLATFORM=null EPUBR_TEST_CONFIG="$T/home/epubr" EPUBR_TEST_WARNING="$a" \
    EPUBR_TEST_SHUTDOWN_LOG="$T/down.log" "$@" $XR ./epubr$EXT --shot s.png >/dev/null 2>&1); }
ext() { fresh; record; mkmod x x -DLIFECYCLE; cp "$T/out/epubr_x.$SO" "$T/modules/"; }
ext; out=$(run ./epubr$EXT --modules-info 2>&1); has "external: reported" "$out" "it needs your approval (external)"; check "external: never started" "$(ran)" ""
if [ -n "$GUI" ]; then
ext; ask "" env; check "no dialog available: exit code" "$?" "0"; check "no dialog: not started" "$(ran)" ""
ext; ask exit env; check "Exit: exit code" "$?" "0"; check "Exit: not started" "$(ran)" ""
ext; ask continue env; check "Continue: started and shut down" "$(ran)" "init-x x "; has "the checked shutdown result is logged" "$(log)" "code 7"
: > "$T/down.log"; ask "" env; check "Continue without remembering asks again" "$(ran)" ""
ext; ask remember env; : > "$T/down.log"; ask "" env; check "remembered: started without a dialog" "$(ran)" "init-x x "
mkmod x x -DLIFECYCLE -DDEP_MIN=1; cp "$T/out/epubr_x.$SO" "$T/modules/"; echo >> "$T/modules/epubr_x.$SO"; : > "$T/down.log"; ask "" env; check "a changed file is asked about again" "$(ran)" ""
ext; record; echo >> "$T/modules/epubr_x.$SO"; out=$(run ./epubr$EXT --modules-info 2>&1); has "modified shipped file" "$out" "approval (modified)"
ext; ask remove:search_x env; check "remove unconfirmed keeps the file" "$([ -f "$T/modules/epubr_x.$SO" ] && echo kept)" "kept"
ext; ask remove:x env EPUBR_TEST_CONFIRM=1; check "remove confirmed deletes the file" "$([ -f "$T/modules/epubr_x.$SO" ] || echo gone)" "gone"; check "removed: never started" "$(ran)" ""
else echo "  skipped: the dialog choices need a display or xvfb-run (sudo apt install xvfb)"; fi

echo "  [9] dependencies, init and failures"
dep() { fresh; for m in "$@"; do cp "$T/out/epubr_$m.$SO" "$T/modules/"; done; record; }
mkmod a a -DLIFECYCLE -DDEP='"search_b"'; mkmod b b -DLIFECYCLE
dep a b; run ./epubr$EXT --modules-info >/dev/null; check "dependency first, shutdown in reverse" "$(ran)" "init-b init-a a b "
dep a; out=$(run ./epubr$EXT --modules-info 2>&1); has "missing dependency" "$out" "requires module \"search_b\", which is not available"; check "not initialised" "$(ran)" ""
mkmod b b -DLIFECYCLE -DINIT_RC=3; dep a b; out=$(run ./epubr$EXT --modules-info 2>&1)
has "init failure" "$out" "init function failed (returned 3)"; has "dependent is not started" "$out" "which did not start"; check "failed module is not shut down" "$(ran)" "init-b "
mkmod b b -DDEP='"search_a"'; dep a b; out=$(run ./epubr$EXT --modules-info 2>&1); has "cycle" "$out" "form a cycle"
mkmod a a -DDEP='"search_b"' -DDEP_MIN=2; mkmod b b; dep a b; out=$(run ./epubr$EXT --modules-info 2>&1); has "version range" "$out" "requires another version"
mkmod a a -DDEP='"search_zz"' -DDEP_FLAGS=EPUBR_DEP_OPTIONAL; dep a; out=$(run ./epubr$EXT --modules-info); has "optional dependency may be absent" "$out" "search  search_a  v"

echo "  [10] core libraries next to the program"
fresh; out=$(run ./epubr$EXT --modules-info); has "core from the program folder" "$out" "epubr_store_sqlite.$SO"; lacks "not from modules/" "$out" "modules.epubr_store_sqlite"
rm -rf "$T/modules"; run ./epubr$EXT --modules-info >/dev/null 2>&1; check "starts without a modules folder" "$?" "0"

if [ $TOS = Windows ]; then
echo "  [11] Windows: where a module's own DLLs are searched"
fresh; mkdir -p "$T/out" "$T/cwd"
printf 'extern "C" __declspec(dllexport) int dep_value() { return 1; }\n' > "$T/dep.cpp"
$CXX -shared -static "$T/dep.cpp" -o "$T/out/zzdep.dll" -Wl,--out-implib,"$T/out/libzzdep.a"
mkmod d d -DUSEDEP -L"$T/out" -lzzdep
cp "$T/out/epubr_d.dll" "$T/modules/"; record
cp "$T/out/zzdep.dll" "$T/cwd/"
out=$(cd "$T/cwd" && set -o pipefail && APPDATA="$T/home" LOCALAPPDATA="$T/xdg" ../epubr.exe --modules-info 2>&1 | tr -d '\r')
check "a missing DLL does not stop the program" "$?" "0"
has "the program really ran" "$out" "search  search_google"
lacks "a DLL in the current directory is not used" "$out" "search  search_d  v"
cp "$T/out/zzdep.dll" "$T/modules/"
out=$(run ./epubr.exe --modules-info); has "a DLL beside the module is found" "$out" "search  search_d  v"
fi

[ $fails -eq 0 ] && echo "  loader tests passed" || { echo "  $fails loader check(s) failed"; exit 1; }
