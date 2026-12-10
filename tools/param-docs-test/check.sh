#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Check that 8814au.conf documents every module parameter, once each.
#
# Code names: the first argument of every module_param, module_param_named,
# module_param_array, module_param_array_named, module_param_string and
# module_param_cb in the *.c and *.h files under ROOT, except tools/.
#
# Documented names: lines of CONF of exactly this form, nothing else:
#
#   #   NAME=DEFAULT  TEXT
#
# (a hash, three spaces, the name, "=", a default without spaces, two spaces,
# the text). Prose, "#options ..." examples and the like do not count.
#
# Then rules.pl, the rules that read the source beyond the names: a "(live)"
# parameter is writable and read after load.
#
# Environment: ROOT (the driver source tree, default ../..) and CONF (default
# $ROOT/8814au.conf), so that mutants.sh can run it on scratch copies.
set -u
LC_ALL=C
export LC_ALL

here=$(cd "$(dirname "$0")" && pwd) || exit 2
ROOT=$(cd "${ROOT:-$here/../..}" && pwd) || exit 2
CONF=${CONF:-$ROOT/8814au.conf}
[ -r "$CONF" ] || { echo "param-docs: cannot read $CONF"; exit 2; }

tmp=$(mktemp -d "${TMPDIR:-/tmp}/param-docs.XXXXXX") || exit 2
trap 'rm -rf "$tmp"' EXIT INT TERM

find "$ROOT" \( -path "$ROOT/tools" -o -name .git \) -prune -o \
	-type f \( -name '*.c' -o -name '*.h' \) -exec perl -0ne \
	'while (/\bmodule_param(?:_named|_array_named|_array|_string|_cb)?\s*\(\s*([A-Za-z_][A-Za-z0-9_]*)\s*,/g) { print "$1\n" }' \
	{} + | sort -u >"$tmp/code" || exit 2

sed -n -E 's/^#   ([A-Za-z0-9_]+)=[^[:space:]]+  [^[:space:]].*$/\1/p' "$CONF" >"$tmp/doc.all"
sort -u "$tmp/doc.all" >"$tmp/doc"

grep -E '^options 8814au ' "$CONF" >"$tmp/optline"
nopt=$(wc -l <"$tmp/optline" | tr -d ' ')
awk '{ for (i = 3; i <= NF; i++) { n = $i; sub(/=.*/, "", n); print n } }' \
	"$tmp/optline" | sort -u >"$tmp/opt"

ncode=$(wc -l <"$tmp/code" | tr -d ' ')
fail=0

report() {
	# $1: what is wrong, $2: file with one name per line
	if [ -s "$2" ]; then
		echo "param-docs: $1: $(tr '\n' ' ' <"$2" | sed 's/ $//')"
		fail=1
	fi
}

if [ "$ncode" -eq 0 ]; then
	echo "param-docs: no module_param in the source under $ROOT"
	fail=1
fi
comm -23 "$tmp/code" "$tmp/doc" >"$tmp/x"
report "not documented in $(basename "$CONF")" "$tmp/x"
comm -13 "$tmp/code" "$tmp/doc" >"$tmp/x"
report "documented but not a module parameter" "$tmp/x"
sort "$tmp/doc.all" | uniq -d >"$tmp/x"
report "documented more than once" "$tmp/x"
if [ "$nopt" -ne 1 ]; then
	echo "param-docs: $nopt active 'options 8814au' lines, want exactly 1"
	fail=1
fi
comm -13 "$tmp/code" "$tmp/opt" >"$tmp/x"
report "on the options line but not a module parameter" "$tmp/x"

perl "$here/rules.pl" "$ROOT" "$CONF" || fail=1

[ "$fail" -eq 0 ] || exit 1
echo "$ncode parameters documented, $(wc -l <"$tmp/opt" | tr -d ' ') on the options line"
