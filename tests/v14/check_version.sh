#!/bin/bash
# The version has one source of truth, include/epubr/version.h. This fails if the MSI's Package.wxs carries a different
# number, or if a release script grew a hard-coded default version again.
P=${1:-$(cd "$(dirname "$0")/../.."; pwd)}
fails=0
v=$(sed -n 's/^#define EPUBR_VERSION "\(.*\)"$/\1/p' "$P/include/epubr/version.h" | head -1)
w=$(awk '/<Package/{f=1} f&&/Version="/{match($0,/Version="[^"]*"/); print substr($0,RSTART+9,RLENGTH-10); exit}' "$P/installer/Package.wxs")
if [ -z "$v" ] || [ "$v" != "$w" ]; then echo "  FAIL: version.h says '$v' but Package.wxs says '$w'"; fails=$((fails+1)); fi
if grep -nE "\\\$Version *= *'[0-9]|^VERSION=\"[0-9]" "$P/installer/build.ps1" "$P/installer/build-linux.sh"; then echo "  FAIL: a release script has a hard-coded default version"; fails=$((fails+1)); fi
grep -q "version.h" "$P/installer/build.ps1" && grep -q "version.h" "$P/installer/build-linux.sh" || { echo "  FAIL: a release script does not read version.h"; fails=$((fails+1)); }
[ $fails -eq 0 ] && echo "  version $v: version.h, Package.wxs and the release scripts agree" || exit 1
