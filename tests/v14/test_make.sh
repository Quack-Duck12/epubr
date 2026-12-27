#!/usr/bin/env bash
# The module-only make targets. Usage: test_make.sh <project dir> (after a normal build). Leaves the modules built.
P=$1; cd "$P" || exit 1
source "$(dirname "$0")/osenv.sh" 2>/dev/null || source tests/v14/osenv.sh
export EPUBR_NO_DIALOG=1
OTHER_OS=$([ $TOS = Windows ] && echo Linux || echo Windows)
fails=0
# the built libraries the program did not accept (names them, so a failure says which)
unapproved() { echo "$1" | grep "needs your approval" | grep -oE "(search_(google|ecosia|wiktionary)|store_sqlite|format_epub|layout_basic|platform_(linux|win))" | sort -u | tr '\n' ' '; }
check() { if [ "$2" = "$3" ]; then echo "  ok:   $1"; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
mk() { "$MAKE_BIN" --no-print-directory STATIC_MODULES= "$@" 2>&1; }
stamp() { stat -c %Y.%y "$1" 2>/dev/null; }
listed() { grep -c " epubr_$2.$SO\$" "$1/epubr.manifest"; }

mk module >/dev/null
app=$(stamp epubr$EXT); other=$(stamp obj/$OSD/release/mods/epubr_search_ecosia.$SO)
touch modules_src/search_google/search_google.cpp
out=$(mk module MODULE=search_google)
check "one module: it is compiled" "$(echo "$out" | grep -c 'search_google.cpp')" 1
check "one module: no other is relinked" "$(stamp obj/$OSD/release/mods/epubr_search_ecosia.$SO)" "$other"
check "the program is not relinked" "$(stamp epubr$EXT)" "$app"
sum=$(sha256sum modules/epubr_search_google.$SO | cut -d' ' -f1)
check "its manifest entry matches" "$(grep -c "^$sum " modules/epubr.manifest)" 1

rec=$(grep ecosia modules/epubr.manifest); echo x >> modules/epubr_search_ecosia.$SO
mk module MODULE=search_google >/dev/null
check "another file's record is not rewritten" "$(grep ecosia modules/epubr.manifest)" "$rec"

trap 'rm -f modules/epubr_search_zz_testuser.$SO' EXIT
echo mine > modules/epubr_search_zz_testuser.$SO
mk module-clean MODULE=search_google >/dev/null
check "module-clean: library removed" "$([ -e modules/epubr_search_google.$SO ] || echo gone)" gone
check "module-clean: entry removed" "$(listed modules search_google)" 0
check "module-clean: others stay" "$(listed modules search_ecosia)" 1
mk module-clean >/dev/null
check "module-clean: a user's own file stays" "$(cat modules/epubr_search_zz_testuser.$SO)" mine
check "module-clean: the program stays" "$(stamp epubr$EXT)" "$app"
rm -f modules/epubr_search_zz_testuser.$SO

mk module MODULE=nope >/dev/null; check "unknown module fails" "$?" 2
rm -f epubr$EXT; mk -j4 module >/dev/null
check "builds without the program" "$([ -e epubr$EXT ] || echo absent)" absent
check "core libraries recorded" "$(listed . store_sqlite)" 1
mk >/dev/null
check "a bare make builds the program" "$([ -x epubr$EXT ] && echo yes)" yes
info=$(HOME=$(native "$(mktemp -d)") APPDATA=$(native "$(mktemp -d)") ./epubr$EXT --modules-info 2>&1); check "program runs" "$?" 0
check "program accepts what make module built" "$(unapproved "$info")" ""

# ---- incremental builds, with a throwaway module so no real source is edited
Z=modules_src/zz_stamptest; G=tests/v14/generated/stamp
cleanz() { rm -rf "$Z" "$G" obj/$OSD/release/m_zz_stamptest obj/$OSD/release/mods/epubr_zz_stamptest.$SO epubr_zz_stamptest.$SO modules/epubr_zz_stamptest.$SO; }
trap 'cleanz; rm -f modules/epubr_search_zz_testuser.$SO; "$MAKE_BIN" -s STATIC_MODULES= module >/dev/null 2>&1' EXIT
cleanz; mkdir -p "$Z/inc" "$G"
printf '#include "inc/z.h"\nint z_c(void) { return Z_VALUE; }\n' > $Z/a.c
printf '#define Z_VALUE 1\n' > $Z/inc/z.h
printf 'int z_cpp() { return 1; }\n' > $Z/b.cpp
printf 'int z_extra() { return 2; }\n' > $G/extra.cpp
one() { mk module MODULE=zz_stamptest "$@"; }
built() { echo "$out" | grep -cE "Compiling .*$1"; }
linked() { echo "$out" | grep -c "Linking module"; }
one >/dev/null
out=$(one); check "nothing changed: nothing built" "$(built .)/$(linked)" 0/0
printf '# a comment\n' > $Z/module.mk; out=$(one); check "comment in module.mk: nothing built" "$(built .)/$(linked)" 0/0
printf 'MOD_LIBS := -lm\n' > $Z/module.mk; out=$(one); check "MOD_LIBS: relinked, not recompiled" "$(built .)/$(linked)" 0/1
printf 'MOD_SHARE := %s/extra.cpp\n' $G > $Z/module.mk; out=$(one); check "MOD_SHARE added: compiled" "$(built extra.cpp)" 1
check "MOD_SHARE added: relinked" "$(linked)" 1
: > $Z/module.mk; out=$(one); check "MOD_SHARE removed: relinked" "$(linked)" 1
sleep 1; printf '#define Z_VALUE 3\n' > $Z/inc/z.h; out=$(one); check "header changed: only its user" "$(built a.c)/$(built b.cpp)" 1/0
out=$(one CUSTOM_FLAGS=-DLEXBOR_STATIC); check "flags changed: recompiled" "$(built b.cpp)" 1
mk -n module MODULE=zz_stamptest CUSTOM_FLAGS=-DPROBE >/dev/null
out=$(one CUSTOM_FLAGS=-DPROBE); check "a dry run records nothing" "$(built b.cpp)" 1
mk --no-print-directory module MODULE=zz_stamptest >/dev/null; out=$(one); check "long options still record" "$(built .)" 0
printf 'MOD_CORE := yes\n' > $Z/module.mk; one >/dev/null
check "core: moved next to the program" "$([ -e epubr_zz_stamptest.$SO ] && [ ! -e modules/epubr_zz_stamptest.$SO ] && echo yes)" yes
check "core: old entry removed" "$(listed modules zz_stamptest)/$(listed . zz_stamptest)" 0/1
printf 'MOD_OS := %s\n' $OTHER_OS > $Z/module.mk; mk module >/dev/null
check "other platform: stale copy removed" "$([ -e epubr_zz_stamptest.$SO ] || echo gone)" gone
# ---- output modes
: > $Z/module.mk; one >/dev/null
touch $Z/b.cpp; sleep 1; touch $Z/b.cpp; out=$(one)
check "steps are tagged" "$(echo "$out" | grep -cE '^\[(MODULE|LINK)\]')" 2
check "commands are hidden" "$(echo "$out" | grep -cE '^g(cc|\+\+) ')" 0
sleep 1; touch $Z/b.cpp; out=$(one V=1); check "V=1 shows the commands" "$(echo "$out" | grep -cE '^g\+\+ ')" 2
sleep 1; touch $Z/b.cpp; out=$(one -s); check "-s is silent" "$out" ""
check "an on-request library with other goals is accepted" "$(mk -j4 module epubr_platform_null.$SO >/dev/null; echo $?)/$(listed . platform_null)/$(listed . store_sqlite)" 0/1/1

# ---- mistakes in module.mk are reported
bad() { printf '%b\n' "$2" > $Z/module.mk; out=$(mk module-info); check "$1: fails" "$?" 2; check "$1: says why" "$(echo "$out" | grep -c "zz_stamptest/module.mk: .*$3")" 1; }
bad "misspelt setting" 'MOD_LIB := sqlite' 'unknown setting MOD_LIB'
bad "MOD_CORE" 'MOD_CORE := true' 'MOD_CORE must be yes or no'
bad "MOD_DEFAULT empty" 'MOD_DEFAULT :=' 'MOD_DEFAULT must be yes or no'
bad "MOD_OS case" 'MOD_OS := windows' 'unknown MOD_OS value'
bad "MOD_SHARE missing" 'MOD_SHARE := nothing/here.cpp' 'file not found'
bad "MOD_SHARE type" 'MOD_SHARE := README.md' '.c and .cpp files only'
bad "MOD_LIBS word" 'MOD_LIBS := sqllite' 'unknown MOD_LIBS word'
printf 'MOD_CORE := no   # a comment\nMOD_OS := Linux Windows\nMOD_LIBS := -lm sqlite\n' > $Z/module.mk
mk module-info >/dev/null; check "valid settings are accepted" "$?" 0
printf 'MOD_CORE := maybe\n' > $Z/module.mk; mk -n clean >/dev/null; check "clean still works with a broken module.mk" "$?" 0
cleanz
sleep 1; touch modules_src/common/urlenc.h; out=$(mk module)
check "shared header: its users rebuild" "$(built search_google.cpp)" 1
check "shared header: others do not" "$(built layout_module.cpp)" 0
# ---- one folder built on two systems (Windows and WSL): the other system's entries stay
printf '%064d epubr_zz_other.dll\n' 0 >> modules/epubr.manifest; mk module >/dev/null
check "a full build keeps the other system's entries" "$(grep -c epubr_zz_other.dll modules/epubr.manifest)" 1
sed -i '/zz_other/d' modules/epubr.manifest

# ---- debug output is separate from release
rel=$(stamp epubr$EXT); relm=$(stamp modules/epubr_search_google.$SO)
mk -j4 debug >/dev/null
check "debug: program and libraries in build/debug" "$([ -x build/debug/epubr$EXT ] && [ -e build/debug/epubr_store_sqlite.$SO ] && [ -e build/debug/modules/epubr_search_google.$SO ] && echo yes)" yes
check "debug: release output untouched" "$(stamp epubr$EXT)/$(stamp modules/epubr_search_google.$SO)" "$rel/$relm"
info=$(cd /tmp && HOME=$(native "$(mktemp -d)") APPDATA=$(native "$(mktemp -d)") "$P/build/debug/epubr$EXT" --modules-info 2>&1); check "debug: accepts its own modules" "$?/$(unapproved "$info")" 0/
mk module-clean MODULE=search_google >/dev/null
check "module-clean covers both outputs" "$([ ! -e modules/epubr_search_google.$SO ] && [ ! -e build/debug/modules/epubr_search_google.$SO ] && echo yes)" yes
mk module >/dev/null

[ $fails -eq 0 ] && echo "  make target tests passed"
exit $fails
