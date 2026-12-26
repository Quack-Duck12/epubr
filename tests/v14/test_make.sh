#!/usr/bin/env bash
# The module-only make targets. Usage: test_make.sh <project dir> (after a normal build). Leaves the modules built.
P=$1; cd "$P" || exit 1
fails=0
check() { if [ "$2" = "$3" ]; then echo "  ok:   $1"; else echo "  FAIL: $1 (got '$2', wanted '$3')"; fails=$((fails+1)); fi; }
mk() { make -s STATIC_MODULES= "$@" 2>&1; }
stamp() { stat -c %Y.%y "$1" 2>/dev/null; }
listed() { grep -c " epubr_$2.so\$" "$1/epubr.manifest"; }

mk module >/dev/null
app=$(stamp epubr); other=$(stamp obj/Linux/release/mods/epubr_search_ecosia.so)
touch modules_src/search_google/search_google.cpp
out=$(mk module MODULE=search_google)
check "one module: it is compiled" "$(echo "$out" | grep -c 'search_google.cpp')" 1
check "one module: no other is relinked" "$(stamp obj/Linux/release/mods/epubr_search_ecosia.so)" "$other"
check "the program is not relinked" "$(stamp epubr)" "$app"
sum=$(sha256sum modules/epubr_search_google.so | cut -d' ' -f1)
check "its manifest entry matches" "$(grep -c "^$sum " modules/epubr.manifest)" 1

rec=$(grep ecosia modules/epubr.manifest); echo x >> modules/epubr_search_ecosia.so
mk module MODULE=search_google >/dev/null
check "another file's record is not rewritten" "$(grep ecosia modules/epubr.manifest)" "$rec"

echo mine > modules/epubr_search_mine.so
mk module-clean MODULE=search_google >/dev/null
check "module-clean: library removed" "$([ -e modules/epubr_search_google.so ] || echo gone)" gone
check "module-clean: entry removed" "$(listed modules search_google)" 0
check "module-clean: others stay" "$(listed modules search_ecosia)" 1
mk module-clean >/dev/null
check "module-clean: a user's own file stays" "$(cat modules/epubr_search_mine.so)" mine
check "module-clean: the program stays" "$(stamp epubr)" "$app"
rm -f modules/epubr_search_mine.so

mk module MODULE=nope >/dev/null; check "unknown module fails" "$?" 2
rm -f epubr; mk -j4 module >/dev/null
check "builds without the program" "$([ -e epubr ] || echo absent)" absent
check "core libraries recorded" "$(listed . store_sqlite)" 1
mk >/dev/null
check "program accepts what make module built" "$(HOME=$(mktemp -d) ./epubr --modules-info 2>&1 | grep -c 'approval')" 0
[ $fails -eq 0 ] && echo "  make target tests passed"
exit $fails
