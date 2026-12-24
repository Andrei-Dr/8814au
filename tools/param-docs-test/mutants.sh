#!/bin/sh
# SPDX-License-Identifier: GPL-2.0
#
# Proof that the check can fail: break a scratch copy of 8814au.conf or of a
# source file in one way at a time and require check.sh to fail, naming the
# problem. The scratch tree holds only the source files that declare module
# parameters and the conf; it must pass the check before any mutant runs. An
# edit that changes nothing is an error too (STALE), so this list cannot
# silently rot.
#
# Each entry: name | file (conf or a path under the tree) | perl substitution
# applied to the whole file | text the check's output must contain.
set -u
cd "$(dirname "$0")" || exit 2
root=$(cd ../.. && pwd) || exit 2
tmp=$(mktemp -d "$PWD/mutant.XXXXXX") || exit 2
# MUTANT_KEEP=1 keeps the scratch directory, with the logs the messages name
trap '[ -n "${MUTANT_KEEP:-}" ] || rm -rf "$tmp"' EXIT
trap 'exit 130' HUP INT TERM
# a kill counts only with a failure line the harness prints: check.sh:53
# report(), :59, :69; rules.pl:93
MV_FAIL='^param-docs: '
. ../lib/mutant-verdict.sh
mv_init

# the scratch tree: the conf plus every .c/.h outside tools/ (the (live) rule
# reads the whole source); built once, each mutated file is put back after
scratch() {
	rm -rf "$tmp" && mkdir -p "$tmp/tree" || exit 2
	cp "$root/8814au.conf" "$tmp/tree/" || exit 2
	(cd "$root" && find . \( -path ./tools -o -path ./python -o -path ./api -o -name .git \) -prune -o \
		-type f \( -name '*.c' -o -name '*.h' \) -print) |
	while IFS= read -r f; do
		mkdir -p "$tmp/tree/$(dirname "$f")" && cp "$root/$f" "$tmp/tree/$f" || exit 2
	done
}

run_check() {
	ROOT="$tmp/tree" CONF="$tmp/tree/8814au.conf" sh ./check.sh >"$tmp/check.log" 2>&1
}

mutant() {
	name=$1 file=$2 subst=$3 want=$4
	[ "$file" = conf ] && file=8814au.conf
	cp "$tmp/tree/$file" "$tmp/orig" || exit 2
	perl -0pi -e "$subst" "$tmp/tree/$file"
	if cmp -s "$tmp/orig" "$tmp/tree/$file"; then
		mv_abort "$name" "STALE: the pattern does not match $file"
	else
		run_check; rc=$?
		if [ "$rc" != 0 ] && ! grep -qF -- "$want" "$tmp/check.log"; then
			mv_abort "$name" "failed without the expected line: $want" "$tmp/check.log"
		else
			# the line shown beside a kill is the expected one
			pd_fail=$MV_FAIL
			MV_FAIL="^param-docs: .*$(printf '%s' "$want" | sed 's/[][\.*^$(){}?+|]/\\&/g')"
			mv_judge "$name" "$rc" "$tmp/check.log"
			MV_FAIL=$pd_fail
		fi
	fi
	cp "$tmp/orig" "$tmp/tree/$file" || exit 2
}

scratch
if ! run_check; then
	echo "BASELINE the unmutated scratch tree fails the check:"
	cat "$tmp/check.log"
	exit 1
fi

mutant "a documented parameter loses its line" conf \
	's/^#   rtw_led_ctrl=[^\n]*\n//m' \
	'not documented in 8814au.conf: rtw_led_ctrl'
mutant "a line documents a name that is not a parameter" conf \
	's/^(#   rtw_led_ctrl=[^\n]*\n)/$1#   rtw_no_such_param=0  Not a parameter\n/m' \
	'documented but not a module parameter: rtw_no_such_param'
mutant "a parameter is documented twice" conf \
	's/^(#   rtw_led_ctrl=[^\n]*\n)/$1#   rtw_led_ctrl=2  Documented again\n/m' \
	'documented more than once: rtw_led_ctrl'
mutant "the options line names a parameter that does not exist" conf \
	's/^(options 8814au [^\n]*)$/$1 rtw_bogus_opt=1/m' \
	'on the options line but not a module parameter: rtw_bogus_opt'
mutant "a new parameter in the source is not documented" os_dep/linux/os_intfs.c \
	's/^(module_param\(rtw_led_ctrl, [^\n]*\n)/$1module_param(rtw_new_thing, int, 0644);\n/m' \
	'not documented in 8814au.conf: rtw_new_thing'
mutant "the STBC mask is no longer a parameter" os_dep/linux/os_intfs.c \
	's/^module_param\(rtw_stbc_cap, [^\n]*\n//m' \
	'documented but not a module parameter: rtw_stbc_cap'
mutant "the options line is commented out" conf \
	's/^options 8814au /#options 8814au /m' \
	"0 active 'options 8814au' lines"

mutant "a parameter read only in loadparam() is marked (live)" conf \
	's/^#   rtw_led_ctrl=1  /#   rtw_led_ctrl=1  (live) /m' \
	'(live) but read only by loadparam(): rtw_led_ctrl'
mutant "a read-only (0444) parameter is marked (live)" conf \
	's/^#   rtw_gro_flush_us=(\S+)  /#   rtw_gro_flush_us=$1  (live) /m' \
	'(live) but not writable after load: rtw_gro_flush_us'
mutant "a documented default differs from the C literal" conf \
	's/^#   rtw_led_ctrl=1  /#   rtw_led_ctrl=2  /m' \
	'default 2 in 8814au.conf, the code says 1: rtw_led_ctrl'
mutant "the C literal of a default changes and the conf does not" os_dep/linux/os_intfs.c \
	's/^int rtw_led_ctrl = 1;/int rtw_led_ctrl = 0;/m' \
	'default 1 in 8814au.conf, the code says 0: rtw_led_ctrl'
mutant "an unset string parameter is documented as empty" conf \
	's/^#   rtw_initmac=unset  /#   rtw_initmac=empty  /m' \
	'default empty in 8814au.conf, the code says unset: rtw_initmac'

rm -rf "$tmp"
mv_summary
