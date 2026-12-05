#!/bin/bash
# usage: shot.sh <exe> <epub> <out.png> [extra args]
exe=$1; epub=$2; out=$3; shift 3
cfg=$(mktemp -d)
XDG_CONFIG_HOME=$cfg HOME=$cfg timeout 60 xvfb-run -a -s "-screen 0 1280x1024x24" $exe --shot $out --w 1000 --h 900 "$@" $epub >/dev/null 2>&1
echo "exit=$? log:"; cat $cfg/epubr/epubr.log 2>/dev/null | grep -v "epubr started" | sed 's/^/   /'
