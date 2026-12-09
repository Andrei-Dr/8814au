#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# The source rules read the driver's lines with their indentation, but a
# reformat that keeps the code (spaces for tabs, a space at the end of a
# line) must not fail them: the same sources with every leading tab made 8
# spaces and a blank put on the end of every line must pass the rules that
# read os_dep/linux and core. A failure here means a rule matches whitespace
# it should not.
set -u
cd "$(dirname "$0")" || exit 2
core=${CORE:-../../core}
osdep=${OSDEP:-../../os_dep/linux}
tmp=$(mktemp -d "$PWD/reformat.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
mkdir "$tmp/core" "$tmp/osdep" || exit 2
for f in "$core"/*.c "$osdep"/*.c; do
	case $f in
	"$core"/*) d=$tmp/core ;;
	*) d=$tmp/osdep ;;
	esac
	perl -pe 's/^(\t+)/" " x (8 * length $1)/e; s/(?<=\S)$/ \t/' "$f" >"$d/${f##*/}" || exit 2
done
if make -s -k CORE="$tmp/core" OSDEP="$tmp/osdep" pn-sites key-sites mode-sites wiring >"$tmp/run.log" 2>&1; then
	echo "reformat: the source rules hold on sources with spaces for tabs and blanks at the ends of lines"
else
	echo "reformat: a source rule fails on a reformat that keeps the code:"
	head -n 20 "$tmp/run.log"
	exit 1
fi
